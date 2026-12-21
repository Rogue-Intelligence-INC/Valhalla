#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint8_t *read_all(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    rewind(f);
    b = malloc((size_t)sz);
    if (!b || fread(b, 1, (size_t)sz, f) != (size_t)sz) {
        free(b);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *n = (size_t)sz;
    return b;
}

static size_t pad512(size_t n) { return (n + 511u) & ~511u; }

int main(int argc, char **argv) {
    const char *boot_path, *stage_path, *kern_path, *wave_path, *out_path;
    uint8_t *boot, *stage, *kern, *wave, *img;
    size_t bn, sn, kn, wn, img_n, off;
    uint32_t stage_secs, kern_lba, kern_secs, wave_lba, wave_secs, data_lba, data_secs;

    if (argc != 6) {
        fprintf(stderr, "usage: mkimg boot.bin stage2.bin kernel.bin val.wave out.img\n");
        return 1;
    }
    boot_path = argv[1];
    stage_path = argv[2];
    kern_path = argv[3];
    wave_path = argv[4];
    out_path = argv[5];

    boot = read_all(boot_path, &bn);
    stage = read_all(stage_path, &sn);
    kern = read_all(kern_path, &kn);
    wave = read_all(wave_path, &wn);
    if (!boot || !stage || !kern || !wave) {
        fprintf(stderr, "cannot read inputs\n");
        return 1;
    }
    if (bn != 512 || boot[510] != 0x55 || boot[511] != 0xAA) {
        fprintf(stderr, "bad boot sector size=%zu\n", bn);
        return 1;
    }
    if (sn < 64 || memcmp(stage, "VALBARE1", 8) != 0) {
        fprintf(stderr, "bad stage2\n");
        return 1;
    }
    if (wn < 16 || memcmp(wave, "WAVE", 4) != 0) {
        fprintf(stderr, "bad wave file\n");
        return 1;
    }

    stage_secs = (uint32_t)(pad512(sn) / 512);
    kern_lba = 1 + stage_secs;
    kern_secs = (uint32_t)(pad512(kn) / 512);
    wave_lba = kern_lba + kern_secs;
    wave_secs = (uint32_t)(pad512(wn - 16) / 512);
    img_n = 512 + pad512(sn) + pad512(kn) + pad512(wn - 16);
    if (img_n < 1474560) img_n = 1474560;
    {
        const char *svc_files[4] = { "out/vfs.wave", "out/ksvc.wave", "out/nsvc.wave", "out/psvc.wave" };
        uint32_t pack_lba = (uint32_t)(img_n / 512);
        size_t pack_n = 512;
        for (int s = 0; s < 4; s++) {
            size_t fn = 0;
            uint8_t *fb = read_all(svc_files[s], &fn);
            if (!fb) { fprintf(stderr, "missing %s\n", svc_files[s]); return 1; }
            pack_n += pad512(fn);
            free(fb);
        }
        img_n = ((size_t)pack_lba * 512) + pack_n;
    }
    data_lba = (uint32_t)(img_n / 512);
    /* VALVOL2: super + a starting container table. The table grows into the heap. */
    data_secs = 1 + 512 + 65536;
    img_n = ((size_t)data_lba + data_secs) * 512;
    img = calloc(1, img_n);
    if (!img) return 1;

    memcpy(img, boot, 512);
    img[0x1F0] = (uint8_t)stage_secs;
    off = 512;
    memcpy(img + off, stage, sn);
    /* Patch stage2 header at image offset 512. */
    memcpy(img + off + 8, &stage_secs, 4);
    memcpy(img + off + 12, &kern_lba, 4);
    memcpy(img + off + 16, &kern_secs, 4);
    {
        uint32_t kb = (uint32_t)kn;
        memcpy(img + off + 20, &kb, 4);
    }
    memcpy(img + off + 24, &wave_lba, 4);
    memcpy(img + off + 28, &wave_secs, 4);
    {
        uint32_t wb = (uint32_t)(wn - 16);
        uint16_t entry = (uint16_t)wave[6] | ((uint16_t)wave[7] << 8);
        uint32_t wave_entry = entry >= 16 ? (uint32_t)(entry - 16) : 0;
        memcpy(img + off + 32, &wb, 4);
        memcpy(img + off + 44, &wave_entry, 4);
    }
    memcpy(img + off + 48, &data_lba, 4);
    memcpy(img + off + 52, &data_secs, 4);
    {
        uint32_t pack_lba = (uint32_t)((512 + pad512(sn) + pad512(kn) + pad512(wn - 16) + 511) / 512);
        if (pack_lba < 2880) pack_lba = 2880;
        memcpy(img + off + 56, &pack_lba, 4);
    }
    off += pad512(sn);
    memcpy(img + off, kern, kn);
    off += pad512(kn);
    memcpy(img + off, wave + 16, wn - 16);

    {
        const char *svc_files[4] = { "out/vfs.wave", "out/ksvc.wave", "out/nsvc.wave", "out/psvc.wave" };
        uint32_t pack_lba = *(uint32_t *)(img + 512 + 56);
        uint8_t *dir = img + (size_t)pack_lba * 512;
        uint32_t cursor = pack_lba + 1;
        memcpy(dir, "SVCP", 4);
        *(uint32_t *)(dir + 8) = 4;
        for (int s = 0; s < 4; s++) {
            size_t fn = 0;
            uint8_t *fb = read_all(svc_files[s], &fn);
            uint8_t *rec = dir + 16 + s * 16;
            if (!fb) return 1;
            *(uint32_t *)rec = (uint32_t)(s + 1);
            *(uint32_t *)(rec + 4) = cursor;
            *(uint32_t *)(rec + 8) = (uint32_t)fn;
            memcpy(img + (size_t)cursor * 512, fb, fn);
            cursor += (uint32_t)(pad512(fn) / 512);
            free(fb);
        }
    }

    {
        uint8_t *vol = img + (size_t)data_lba * 512;
        uint32_t nodes = 64;
        uint32_t heap = data_lba + 1 + nodes / 2;
        uint32_t next_id = 1;
        int slot = 0;
        const char *seeds[][2] = {
            { "out/hello_run.wave", "/hello.wave" },
            { "out/spin_run.wave", "/spin.wave" },
            { "out/wavec_bare.wave", "/wavec.wave" },
            { "out/ksvc.wave", "/ksvc.wave" },
            { "out/vfs.wave", "/vfs.wave" },
            { "gates/hello.wave", "/gates/hello.wave" },
            { "gates/rule.wave", "/gates/rule.wave" },
            { "gates/spin.wave", "/gates/spin.wave" },
            { "gates/www.txt", "/www.txt" },
            { "gates/netid.wave", "/gates/netid.wave" },
            { "gates/span.txt", "/gates/span.txt" },
            { "out/touch.wave", "/tools/touch.wave" },
            { "out/head.wave", "/tools/head.wave" },
            { "out/tail.wave", "/tools/tail.wave" },
            { "out/wc.wave", "/tools/wc.wave" },
            { "out/grep.wave", "/tools/grep.wave" },
            { "out/find.wave", "/tools/find.wave" },
            { "out/date.wave", "/tools/date.wave" },
            { "out/sleep.wave", "/tools/sleep.wave" },
            { "out/df.wave", "/tools/df.wave" },
            { "out/du.wave", "/tools/du.wave" },
            { "out/sort.wave", "/tools/sort.wave" },
            { "out/uniq.wave", "/tools/uniq.wave" },
            { "out/cut.wave", "/tools/cut.wave" },
            { "out/tr.wave", "/tools/tr.wave" },
            { "out/tee.wave", "/tools/tee.wave" },
            { "out/more.wave", "/tools/more.wave" },
            { "out/diff.wave", "/tools/diff.wave" },
            { "out/basename.wave", "/tools/basename.wave" },
            { "out/dirname.wave", "/tools/dirname.wave" },
            { "out/hexdump.wave", "/tools/hexdump.wave" },
            { NULL, NULL }
        };
        memcpy(vol, "VALVOL02", 8);
        *(uint32_t *)(vol + 8) = 2;
        *(uint32_t *)(vol + 12) = nodes;
        *(uint32_t *)(vol + 16) = 256;
        *(uint32_t *)(vol + 416) = nodes;
        *(uint32_t *)(vol + 420) = 0;
        for (int s = 0; s < 4; s++) {
            uint8_t *ct;
            const char *path;
            const char *name;
            size_t plen, nlen, i;
            if (s == 0) path = "/";
            else if (s == 1) path = "/out";
            else if (s == 2) path = "/gates";
            else path = "/tools";
            ct = vol + 512 + slot * 256;
            memset(ct, 0, 256);
            *(uint32_t *)(ct + 0) = 1;
            *(uint32_t *)(ct + 4) = next_id++;
            *(uint32_t *)(ct + 8) = 1;
            *(uint32_t *)(ct + 12) = 2;
            *(uint32_t *)(ct + 20) = 0755;
            *(uint32_t *)(ct + 24) = 1;
            *(uint32_t *)(ct + 44) = 1;
            *(uint32_t *)(ct + 32) = 2;
            plen = strlen(path);
            memcpy(ct + 128, path, plen);
            name = path[1] ? path + 1 : path;
            if (path[0] == '/' && path[1] == 0) name = "/";
            nlen = strlen(name);
            memcpy(ct + 64, name, nlen);
            slot++;
        }
        for (int s = 0; seeds[s][0]; s++) {
            size_t fn = 0;
            uint8_t *fb = read_all(seeds[s][0], &fn);
            uint8_t *ct;
            uint32_t secs, lba;
            const char *path = seeds[s][1];
            const char *base = path;
            if (!fb) continue;
            if (fn > 262144) { free(fb); continue; }
            ct = vol + 512 + slot * 256;
            memset(ct, 0, 256);
            *(uint32_t *)(ct + 0) = 1;
            *(uint32_t *)(ct + 4) = next_id++;
            *(uint32_t *)(ct + 8) = 1;
            *(uint32_t *)(ct + 12) = 1;
            *(uint32_t *)(ct + 20) = (path[1] == 't' && path[2] == 'o') ? 0755 : 0644;
            *(uint32_t *)(ct + 24) = 1;
            *(uint32_t *)(ct + 44) = 1;
            *(uint32_t *)(ct + 28) = (uint32_t)fn;
            *(uint32_t *)(ct + 32) = 2;
            secs = (uint32_t)((fn + 4095u) / 4096u * 8u);
            if (secs < 8) secs = 8;
            lba = heap;
            heap += secs;
            *(uint32_t *)(ct + 52) = lba;
            *(uint32_t *)(ct + 56) = secs;
            memcpy(ct + 128, path, strlen(path));
            for (const char *p = path; *p; p++) if (*p == '/') base = p + 1;
            memcpy(ct + 64, base, strlen(base));
            memcpy(img + (size_t)lba * 512, fb, fn);
            free(fb);
            slot++;
        }
        *(uint32_t *)(vol + 20) = heap;
        *(uint32_t *)(vol + 24) = next_id;
    }

    FILE *f = fopen(out_path, "wb");
    if (!f || fwrite(img, 1, img_n, f) != img_n) {
        fprintf(stderr, "cannot write %s\n", out_path);
        return 1;
    }
    fclose(f);
    printf("wrote %s bytes=%zu stage2=%u kernel_lba=%u wave_lba=%u data_lba=%u data_secs=%u\n",
           out_path, img_n, stage_secs, kern_lba, wave_lba, data_lba, data_secs);
    free(img);
    free(boot);
    free(stage);
    free(kern);
    free(wave);
    return 0;
}
