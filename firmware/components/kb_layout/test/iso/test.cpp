/* The ISO keys left of Enter (HID 0x31 or 0x32) and left of Z (0x64)
 * type something on every layout. See run.sh. */
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "kb_layout.h"

static int s_fail;

/* What a key types; a dead key is typed twice and gives its accent. */
static const char *type(uint8_t key, uint8_t mod)
{
    const char *s = kb_layout_translate(key, mod);
    if (!s && kb_layout_dead_key_pending()) s = kb_layout_translate(key, mod);
    return s ? s : "";
}

static void expect(const char *layout, uint8_t key, uint8_t mod, const char *want)
{
    int id = 0;
    while (id < KB_LAYOUT_COUNT &&
           strcmp(kb_layout_name((kb_layout_id_t)id), layout) != 0) id++;
    if (id == KB_LAYOUT_COUNT || !kb_layout_select((kb_layout_id_t)id)) {
        printf("FAIL %s: not in this build\n", layout);
        s_fail++;
        return;
    }
    const char *got = type(key, mod);
    if (strcmp(got, want) != 0) {
        printf("FAIL %s key %02x mod %02x: \"%s\", not \"%s\"\n",
               layout, key, mod, got, want);
        s_fail++;
    }
}

int main(void)
{
    const uint8_t SHIFT = 0x02;
    static const uint8_t KEYS[] = { 0x31, 0x32, 0x64 };
    int n = 0;

    for (int id = 0; id < KB_LAYOUT_COUNT; id++)
        kb_layout_set_active((kb_layout_id_t)id, true);
    for (int id = 0; id < KB_LAYOUT_COUNT; id++, n++) {
        const char *name = kb_layout_name((kb_layout_id_t)id);
        if (!kb_layout_select((kb_layout_id_t)id)) {
            printf("FAIL %s: cannot be selected\n", name);
            s_fail++;
            continue;
        }
        for (uint8_t key : KEYS) {
            for (uint8_t mod : { (uint8_t)0, SHIFT }) {
                if (!type(key, mod)[0]) {
                    printf("FAIL %s key %02x mod %02x: nothing\n", name, key, mod);
                    s_fail++;
                }
            }
        }
    }

    for (const char *l : { "US", "UA", "HE", "PL", "DV", "CLM" }) {
        expect(l, 0x64, 0, "\\");
        expect(l, 0x64, SHIFT, "|");
    }
    expect("US", 0x31, 0, "\\");
    expect("US", 0x32, 0, "\\");
    expect("US", 0x32, SHIFT, "|");
    for (uint8_t key : { (uint8_t)0x31, (uint8_t)0x32 }) {
        expect("UA", key, 0, "\xD2\x91");
        expect("UA", key, SHIFT, "\xD2\x90");
    }
    /* Layouts with their own characters keep them. */
    expect("DE", 0x64, 0, "<");
    expect("DE", 0x32, 0, "#");
    expect("FR", 0x64, SHIFT, ">");
    expect("DE-CH", 0x32, 0, "$");
    expect("GB", 0x32, 0, "#");

    printf("%d layouts, %d failures\n", n, s_fail);
    return s_fail != 0;
}
