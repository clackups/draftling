/* Host test of wifi_cfg.c: both formats, limits, the writer and put. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wifi_cfg.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int parse(const char *s, wifi_network_t *n)
{
    memset(n, 0x5a, sizeof(wifi_network_t) * WIFI_CFG_MAX_NETWORKS);
    return wifi_cfg_parse(s, strlen(s), n, WIFI_CFG_MAX_NETWORKS);
}

int main(void)
{
    wifi_network_t n[WIFI_CFG_MAX_NETWORKS];

    /* The original format. */
    CHECK(parse("Home\nsecret\n", n) == 1);
    CHECK(!strcmp(n[0].ssid, "Home") && !strcmp(n[0].pass, "secret"));
    CHECK(parse("Home\r\nsecret\r\n", n) == 1 && !strcmp(n[0].pass, "secret"));
    CHECK(parse("Home\n", n) == 1 && !strcmp(n[0].pass, ""));
    CHECK(parse("Home", n) == 1 && !strcmp(n[0].pass, ""));
    CHECK(parse("Home\n\n", n) == 1 && !strcmp(n[0].pass, ""));
    CHECK(parse("Ho me \n pass word \n", n) == 1 &&
          !strcmp(n[0].ssid, "Ho me ") && !strcmp(n[0].pass, " pass word "));
    CHECK(parse("#hash\nx\n", n) == 1 && !strcmp(n[0].ssid, "#hash"));
    CHECK(parse("a=b\nssid=x\n", n) == 1 && !strcmp(n[0].ssid, "a=b"));
    CHECK(parse("", n) == 0);
    CHECK(parse("\n", n) == 0);
    CHECK(parse("123456789012345678901234567890123\npw\n", n) == 0);
    CHECK(parse("12345678901234567890123456789012\npw\n", n) == 1);

    /* The current format: quoted values. */
    CHECK(parse("ssid=\"Home\"\npassword=\"secret\"\n\nssid=\"Work\"\npassword= \" w=1 \" \n", n) == 2);
    CHECK(!strcmp(n[0].ssid, "Home") && !strcmp(n[0].pass, "secret"));
    CHECK(!strcmp(n[1].ssid, "Work") && !strcmp(n[1].pass, " w=1 "));
    CHECK(parse("# comment\n\n  SSID = \"Cafe\"\n# x\nPassword=\"\"\nssid=\"Open\"\n", n) == 2);
    CHECK(!strcmp(n[0].ssid, "Cafe") && !strcmp(n[0].pass, "") && !strcmp(n[1].ssid, "Open"));
    CHECK(parse("ssid=\"A\"\npass=\"p1\"\nssid=\"A\"\npassword=\"p2\"\nssid=\"\"\npassword=\"x\"\n", n) == 1 &&
          !strcmp(n[0].pass, "p1"));
    CHECK(parse("ssid=\"A\"\r\npassword=\"p\"\r\n", n) == 1 && !strcmp(n[0].pass, "p"));
    CHECK(parse("ssidx=A\npassword=p\n", n) == 1 && !strcmp(n[0].ssid, "ssidx=A"));
    /* Escapes: \" and \; another backslash stays. */
    CHECK(parse("ssid=\"Joe\\\"s \\\\ net\"\npassword=\"a\\b\\\"\"\n", n) == 1);
    CHECK(!strcmp(n[0].ssid, "Joe\"s \\ net") && !strcmp(n[0].pass, "a\\b\""));
    /* Not quoted, an unescaped quote, an escaped closing quote, text
     * after the quote: the network is skipped. */
    CHECK(parse("ssid=Home\npassword=\"x\"\nssid=\"B\"\n", n) == 1 && !strcmp(n[0].ssid, "B"));
    CHECK(parse("ssid=\"A\"\npassword=secret\nssid=\"B\"\n", n) == 1 && !strcmp(n[0].ssid, "B"));
    CHECK(parse("ssid=\"A\"B\"\nssid=\"C\"\n", n) == 1 && !strcmp(n[0].ssid, "C"));
    CHECK(parse("ssid=\"A\\\"\nssid=\"C\"\n", n) == 1 && !strcmp(n[0].ssid, "C"));
    CHECK(parse("ssid=\"A\" x\nssid=\"C\"\n", n) == 1 && !strcmp(n[0].ssid, "C"));
    CHECK(parse("ssid=\"\nssid=\"C\"\n", n) == 1 && !strcmp(n[0].ssid, "C"));
    /* Escapes count once toward the length limits. */
    CHECK(parse("ssid=\"1234567890123456789012345678901\\\"\"\n", n) == 1 &&
          strlen(n[0].ssid) == 32);
    CHECK(parse("ssid=\"A\"\npassword=\"12345678901234567890123456789012345678901234567890123456789012345\"\n"
                "ssid=\"B\"\n", n) == 1 && !strcmp(n[0].ssid, "B"));
    {
        char big[2048] = "";
        for (int i = 0; i < 12; i++) {
            char l[64];
            snprintf(l, sizeof(l), "ssid=\"N%d\"\npassword=\"p%d\"\n", i, i);
            strcat(big, l);
        }
        CHECK(parse(big, n) == WIFI_CFG_MAX_NETWORKS);
        CHECK(!strcmp(n[7].ssid, "N7"));
    }
    /* Not NUL-terminated at len, and a NUL inside. */
    CHECK(wifi_cfg_parse("ssid=\"A\"\npassword=\"p\"XYZ", 21, n, 8) == 1 && !strcmp(n[0].pass, "p"));
    CHECK(wifi_cfg_parse("ssid=\"A\"\0ssid=\"B\"", 17, n, 8) == 1);

    /* Writer: round trip. */
    {
        wifi_network_t w[4] = { { "Home", "secret" }, { "Open", "" }, { " s p ", "x= y " },
                                { "q\"\\", "\\\"" } };
        char out[WIFI_CFG_TEXT_MAX];
        int len = wifi_cfg_format(w, 4, out, sizeof(out));
        CHECK(len > 0 && (size_t)len == strlen(out));
        CHECK(strstr(out, "ssid=\"Home\"\npassword=\"secret\"\n") != NULL);
        CHECK(strstr(out, "ssid=\"q\\\"\\\\\"\n") != NULL);
        CHECK(wifi_cfg_parse(out, (size_t)len, n, 8) == 4);
        for (int i = 0; i < 4; i++)
            CHECK(!strcmp(n[i].ssid, w[i].ssid) && !strcmp(n[i].pass, w[i].pass));
        CHECK(wifi_cfg_format(w, 3, out, 20) == -1);
        wifi_network_t full[WIFI_CFG_MAX_NETWORKS];
        for (int i = 0; i < WIFI_CFG_MAX_NETWORKS; i++) {
            /* Every byte escaped: the longest text. */
            memset(full[i].ssid, '"', 32); full[i].ssid[32] = 0;
            full[i].ssid[0] = (char)('a' + i);
            memset(full[i].pass, '\\', 64); full[i].pass[64] = 0;
        }
        len = wifi_cfg_format(full, WIFI_CFG_MAX_NETWORKS, out, sizeof(out));
        CHECK(len > 0);
        CHECK(wifi_cfg_parse(out, (size_t)len, n, 8) == 8 && !strcmp(n[7].pass, full[7].pass));
        wifi_network_t bad = { "a\nb", "" };
        CHECK(wifi_cfg_format(&bad, 1, out, sizeof(out)) == -1);
    }

    /* Put. */
    {
        wifi_network_t w[3];
        int c = 0;
        c = wifi_cfg_put(w, c, 3, "A", "pa");
        c = wifi_cfg_put(w, c, 3, "B", "pb");
        CHECK(c == 2);
        c = wifi_cfg_put(w, c, 3, "A", "");          /* keeps "pa" */
        CHECK(c == 2 && !strcmp(w[0].pass, "pa"));
        c = wifi_cfg_put(w, c, 3, "A", "new");
        CHECK(c == 2 && !strcmp(w[0].pass, "new") && !strcmp(w[1].ssid, "B"));
        c = wifi_cfg_put(w, c, 3, "C", "");
        c = wifi_cfg_put(w, c, 3, "D", "pd");        /* full: replaces C */
        CHECK(c == 3 && !strcmp(w[2].ssid, "D") && !strcmp(w[2].pass, "pd"));
        CHECK(wifi_cfg_put(w, c, 3, "", "x") == -1);
        CHECK(wifi_cfg_put(w, c, 3, "a\nb", "x") == -1);
        CHECK(wifi_cfg_put(w, c, 3, "E", "x ") == 3 && !strcmp(w[2].pass, "x "));   /* spaces kept */
        CHECK(wifi_cfg_put(w, c, 3, "123456789012345678901234567890123", "") == -1);
    }

    printf(fails ? "%d failure(s)\n" : "wifi_cfg: all tests passed\n", fails);
    return fails != 0;
}
