// Host-only visual proof for the Seed7 renderer: render a representative screen
// to a PPM so we can confirm text is crisp at the small sizes that were mushy
// under ImGui. Not built for the Switch.
#include "../include/gfx.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>

using namespace gfx;

static std::vector<unsigned char> load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> v(n);
    fread(v.data(), 1, n, f); fclose(f);
    return v;
}

// palette (same bytes as the app)
static const Color BG = rgba(11, 18, 32), PANEL = rgba(18, 26, 43), PANEL2 = rgba(25, 35, 58),
                   LINE = rgba(38, 50, 77), TEXT = rgba(232, 237, 245), MUTED = rgba(142, 154, 179),
                   ACCENT = rgba(47, 140, 255), ACCENT2 = rgba(255, 196, 64), GOLD = rgba(217, 182, 94),
                   OK = rgba(60, 207, 145), WHITE = rgba(255, 255, 255), SEL = rgba(36, 70, 122);

static void panel(float x, float y, float w, float h) {
    rounded_rect(x, y, w, h, 16, PANEL);
    stroke_rounded_rect(x, y, w, h, 16, 1.5f, LINE);
}

int main() {
    const char *base = "/Users/herbrax/Documents/GitHub/Seed7/assets/fonts/";
    auto reg = load((std::string(base) + "NotoSans-Regular.ttf").c_str());
    auto bold = load((std::string(base) + "NotoSans-SemiBold.ttf").c_str());
    auto mono = load((std::string(base) + "IBMPlexMono-Medium.ttf").c_str());
    if (!init_fonts(reg.data(), reg.size(), bold.data(), bold.size(), mono.data(), mono.size())) {
        fprintf(stderr, "font init failed\n"); return 1;
    }

    const int W = 1920, H = 1080;
    std::vector<Color> px(W * H);
    Canvas cv{px.data(), W, H, W};
    begin(cv);
    fill_rect(0, 0, W, H, BG);

    // top bar wordmark
    text(FONT_MONO, 48, 36, 24, rgba(245, 243, 236), "Seed7");

    // ---- guide reader panel at ~90% ----
    float mw = 1728, mh = 972, mx = (W - mw) / 2, my = (H - mh) / 2;
    panel(mx, my, mw, mh);
    text(FONT_BOLD, 32, mx + 40, my + 26, ACCENT2, "90DNS on Switch 2");
    fill_rect(mx + 40, my + 70, mw - 80, 2, LINE);

    float yy = my + 92;
    auto H1 = [&](const char *s){ text(FONT_BOLD, 34, mx + 40, yy, ACCENT2, s); yy += 50; };
    auto H2 = [&](const char *s){ yy += 8; text(FONT_BOLD, 28, mx + 40, yy, TEXT, s); yy += 40; };
    auto H3 = [&](const char *s){ yy += 6; text(FONT_BOLD, 24, mx + 40, yy, ACCENT, s); yy += 34; };
    auto P  = [&](const char *s){ text(FONT_REGULAR, 21, mx + 40, yy, TEXT, s); yy += 30; };
    auto BU = [&](const char *s){ fill_circle(mx + 44, yy + 11, 4, ACCENT); text(FONT_REGULAR, 21, mx + 70, yy, TEXT, s); yy += 30; };
    auto NU = [&](const char *s){ text(FONT_REGULAR, 21, mx + 46, yy, TEXT, s); yy += 30; };
    auto QU = [&](const char *s){ fill_rect(mx + 40, yy, 4, 26, GOLD); text(FONT_REGULAR, 21, mx + 62, yy, GOLD, s); yy += 30; };

    H1("Setting up 90DNS on the Switch 2 (without touching Nintendo's servers)");
    P("90DNS is a public DNS service that answers Nintendo's connectivity checks and blocks the rest, so the");
    P("console can be online for local/network tools without reaching Nintendo (no updates, eShop, telemetry).");
    yy += 10;
    P("Public servers (from the official guide, https://a.gitlab.io/90dns/):");
    BU("Primary: 207.246.121.77");
    BU("Secondary: 163.172.141.219");
    yy += 6;
    QU("Do the DNS connectivity test on a PC/phone first; some ISPs hijack DNS and 90DNS won't work.");
    yy += 6; fill_rect(mx + 56, yy, mw - 112, 2, LINE); yy += 22;
    H2("The \"fake password first\" method");
    P("The idea: save the Wi-Fi network with a wrong password so the console never connects and never leaks,");
    P("then edit that saved network's DNS before you put the real password in.");
    yy += 6;
    H3("0. Safety before you start");
    BU("If airplane mode is on and a Wi-Fi network is already saved: power off your router first.");
    BU("In System Settings -> Internet, delete every network you are not using.");
    yy += 6;
    H3("1. Save the network with a fake password");
    NU("1. Open System Settings -> Internet -> Internet Settings.");
    NU("2. Select your Wi-Fi SSID.");
    NU("3. Enter a wrong password of at least 8 characters (e.g. 12345678) and confirm.");
    NU("4. Do not let it connect/test yet.");

    // footer
    text(FONT_BOLD, 22, mx + 40, my + mh - 52, MUTED, "Up/Down scroll   B back");
    text(FONT_REGULAR, 20, mx + mw - 160, my + mh - 52, MUTED, "1-34 / 92");

    // write PPM
    FILE *o = fopen("/Users/herbrax/Documents/GitHub/Seed7/tools/gfxtest.ppm", "wb");
    fprintf(o, "P6\n%d %d\n255\n", W, H);
    std::vector<unsigned char> rowbuf(W * 3);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            Color c = px[y * W + x];
            rowbuf[x * 3 + 0] = c & 0xFF;
            rowbuf[x * 3 + 1] = (c >> 8) & 0xFF;
            rowbuf[x * 3 + 2] = (c >> 16) & 0xFF;
        }
        fwrite(rowbuf.data(), 1, W * 3, o);
    }
    fclose(o);
    printf("wrote gfxtest.ppm\n");
    return 0;
}
