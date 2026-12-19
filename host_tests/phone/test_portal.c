#include "flight_portal.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static flight_portal_result parse(const char *body, flight_portal_form *f)
{
    return flight_portal_parse(body, strlen(body), f);
}

int main(void)
{
    flight_portal_form f;
    assert(parse("s=Home+Net&p=hunter22pw&loc=32.2226%2C+-110.9747", &f) == FLIGHT_PORTAL_OK);
    assert(!strcmp(f.ssid, "Home Net") && !strcmp(f.password, "hunter22pw"));
    assert(fabs(f.latitude - 32.2226) < 1e-9 && fabs(f.longitude + 110.9747) < 1e-9 && !f.query[0]);
    assert(parse("loc=32.2+-110.9&p=&s=Open%26Cafe", &f) == FLIGHT_PORTAL_OK && !strcmp(f.ssid, "Open&Cafe") && !f.password[0]);
    assert(parse("s=a&p=abcdefgh&loc=-33.9;151.2&x=ignored", &f) == FLIGHT_PORTAL_OK);
    assert(parse("s=a&p=abcdefgh", &f) == FLIGHT_PORTAL_BAD_FORM);
    assert(parse("s=&p=abcdefgh&loc=1,2", &f) == FLIGHT_PORTAL_BAD_SSID);
    assert(parse("s=123456789012345678901234567890123&p=abcdefgh&loc=1,2", &f) == FLIGHT_PORTAL_BAD_SSID);
    assert(parse("s=12345678901234567890123456789012&p=abcdefgh&loc=1,2", &f) == FLIGHT_PORTAL_OK);
    assert(parse("s=a&p=short77&loc=1,2", &f) == FLIGHT_PORTAL_BAD_PASSWORD);
    char longpass[200] = "s=a&loc=1,2&p=";
    for (int i = 0; i < 64; ++i) strcat(longpass, "x");
    assert(parse(longpass, &f) == FLIGHT_PORTAL_BAD_PASSWORD);
    assert(parse("s=a&p=abcdefgh&loc=91,0", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=10,181", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    /* Plain text is a place to geocode once Wi-Fi is up. */
    assert(parse("s=a&p=abcdefgh&loc=hello", &f) == FLIGHT_PORTAL_OK && !strcmp(f.query, "hello"));
    assert(parse("s=Home&p=hunter22pw&loc=123+Main+St%2C+Tucson%2C+AZ", &f) == FLIGHT_PORTAL_OK);
    assert(!strcmp(f.query, "123 Main St, Tucson, AZ") && f.latitude == 0 && f.longitude == 0);
    assert(parse("s=Home&p=hunter22pw&loc=++85701++", &f) == FLIGHT_PORTAL_OK && !strcmp(f.query, "85701"));
    assert(parse("s=Home&p=hunter22pw&loc=85701-1234", &f) == FLIGHT_PORTAL_OK && !strcmp(f.query, "85701-1234"));
    assert(parse("s=Home&p=hunter22pw&loc=Tucson%2C%20AZ", &f) == FLIGHT_PORTAL_OK && !strcmp(f.query, "Tucson, AZ"));
    assert(parse("s=Home&p=hunter22pw&loc=-33.9%2C+151.2", &f) == FLIGHT_PORTAL_OK && !f.query[0] &&
           fabs(f.latitude + 33.9) < 1e-9);
    assert(parse("s=a&p=abcdefgh&loc=", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=+++", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=%3Cscript%3E", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=a%01b", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=12", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=%zz", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    {
        /* Longest address (95 bytes), every byte escaped, with the longest SSID and password. */
        static char body[FLIGHT_PORTAL_BODY_MAX + 8];
        strcpy(body, "s=");
        for (int i = 0; i < 32; ++i) strcat(body, "%41");
        strcat(body, "&p=");
        for (int i = 0; i < 63; ++i) strcat(body, "%62");
        strcat(body, "&loc=");
        for (int i = 0; i < 95; ++i) strcat(body, "%61");
        assert(strlen(body) + 3 <= FLIGHT_PORTAL_BODY_MAX);
        assert(parse(body, &f) == FLIGHT_PORTAL_OK && strlen(f.query) == 95 && strlen(f.ssid) == 32);
        strcat(body, "%61");
        assert(parse(body, &f) == FLIGHT_PORTAL_BAD_LOCATION);
    }
    assert(parse("s=a&p=abcdefgh&loc=1,2,3", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a&p=abcdefgh&loc=nan,1", &f) == FLIGHT_PORTAL_BAD_LOCATION);
    assert(parse("s=a%2&p=abcdefgh&loc=1,2", &f) == FLIGHT_PORTAL_BAD_SSID);
    assert(parse("s=a%00b&p=abcdefgh&loc=1,2", &f) == FLIGHT_PORTAL_BAD_SSID);
    assert(parse("s=a%zzb&p=abcdefgh&loc=1,2", &f) == FLIGHT_PORTAL_BAD_SSID);
    assert(flight_portal_parse("s=a", 0, &f) == FLIGHT_PORTAL_BAD_FORM);
    char big[FLIGHT_PORTAL_BODY_MAX + 2];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = 0;
    assert(parse(big, &f) == FLIGHT_PORTAL_BAD_FORM);
    for (int r = 0; r <= FLIGHT_PORTAL_BAD_LOCATION; ++r) assert(flight_portal_result_text(r)[0]);
    assert(strstr(flight_portal_result_text(FLIGHT_PORTAL_BAD_LOCATION), "ZIP"));

    char decoded[8];
    assert(flight_form_decode("a+b%20c", 7, decoded, sizeof decoded) && !strcmp(decoded, "a b c"));
    assert(!flight_form_decode("%2", 2, decoded, sizeof decoded));
    assert(!flight_form_decode("%00", 3, decoded, sizeof decoded));
    assert(!flight_form_decode("abcdefgh", 8, decoded, sizeof decoded));
    assert(flight_form_decode("abcdefg", 7, decoded, sizeof decoded));
    assert(!flight_form_decode("a\0b", 3, decoded, sizeof decoded));
    assert(!flight_form_decode("a", 1, NULL, 4) && !flight_form_decode("a", 1, decoded, 0));

    static char page[8192];
    size_t n = flight_portal_page(page, sizeof page, "Airspace-Setup-<1A2B>", "Bad <script>", true);
    assert(n && n == strlen(page) && strstr(page, "&lt;script&gt;") && !strstr(page, "<script>"));
    assert(strstr(page, "Airspace-Setup-&lt;1A2B&gt;") && strstr(page, "action=/save") && strstr(page, "name=loc"));
    assert(strstr(page, "Home location (address, ZIP, or lat, lon)") && strstr(page, "placeholder='123 Main St, Tucson, AZ'"));
    assert(strstr(page, "maxlength=95") && !strstr(page, "inputmode=decimal"));
    assert(flight_portal_page(page, sizeof page, "x", "Looking up \"85701\"", false) && strstr(page, "<div class=ok>") &&
           strstr(page, "Looking up &quot;85701&quot;"));
    assert(!flight_portal_page(page, 64, "x", NULL, false));
    assert(flight_portal_done_page(page, sizeof page) && strstr(page, "Saved"));
    const char *dump = getenv("FLIGHT_PORTAL_HTML");
    if (dump) {
        FILE *file = fopen(dump, "w");
        assert(file);
        fputs(page, file);
        flight_portal_page(page, sizeof page, "Airspace-Setup-1A2B", NULL, false);
        fclose(file);
        file = fopen(dump, "w");
        fputs(page, file);
        fclose(file);
    }

    /* DNS: query for connectivitycheck.gstatic.com A IN, RD set */
    const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t q[64] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    size_t len = 12;
    const char *labels[] = {"connectivitycheck", "gstatic", "com"};
    for (int i = 0; i < 3; ++i) { q[len++] = (uint8_t)strlen(labels[i]); memcpy(q + len, labels[i], strlen(labels[i])); len += strlen(labels[i]); }
    q[len++] = 0; q[len++] = 0; q[len++] = 1; q[len++] = 0; q[len++] = 1;
    uint8_t out[128];
    size_t rn = flight_portal_dns_reply(q, len, out, sizeof out, ip);
    assert(rn == len + 16 && out[0] == 0x12 && out[1] == 0x34 && (out[2] & 0x80) && (out[2] & 1) && out[7] == 1);
    assert(!memcmp(out + rn - 4, ip, 4) && out[len] == 0xc0 && out[len + 1] == 0x0c);
    q[len - 3] = 28; /* AAAA: empty answer */
    rn = flight_portal_dns_reply(q, len, out, sizeof out, ip);
    assert(rn == len && out[7] == 0);
    q[len - 3] = 1;
    assert(!flight_portal_dns_reply(q, len - 1, out, sizeof out, ip));      /* truncated */
    assert(!flight_portal_dns_reply(q, len, out, len + 10, ip));           /* no room */
    q[2] |= 0x80; assert(!flight_portal_dns_reply(q, len, out, sizeof out, ip)); q[2] &= 0x7f;
    q[5] = 2; assert(!flight_portal_dns_reply(q, len, out, sizeof out, ip)); q[5] = 1;
    q[12] = 0xc0; assert(!flight_portal_dns_reply(q, len, out, sizeof out, ip)); q[12] = 17;
    q[12] = 60; assert(!flight_portal_dns_reply(q, len, out, sizeof out, ip)); q[12] = 17; /* label runs past end */
    assert(flight_portal_dns_reply(q, len, out, sizeof out, ip));
    puts("portal parse, page escaping and captive DNS tests passed");
    return 0;
}
