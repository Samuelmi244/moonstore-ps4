// Moon Store - tela da loja (PS4 / OpenOrbis)
#include <stdint.h>
#ifdef __ORBIS__
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <string.h>
#include <math.h>
#ifdef PREVIEW
#include <ft2build.h>
#include FT_FREETYPE_H
#else
#include <sstream>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include "../../_common/graphics.h"
#include "../../_common/log.h"
std::stringstream debugLogStream;
#endif

#define W 1920
#define H 1080

// ====== SEUS JOGOS: mude os nomes e descrições aqui ======
struct Game { const char *name, *genre, *line1, *line2; uint32_t top, bottom; const char *url; const char *img; };
static const Game games[] = {
    {"FC 26", "Esporte", "Jogo de futebol", "Aperte X para baixar e instalar.", 0x1a8c3a, 0x0d4a1f, "https://github.com/Samuelmi244/moonstore-ps4/releases/download/v1/fc26.pkg", "https://raw.githubusercontent.com/Samuelmi244/moonstore-ps4/main/capa.png"},
    {"Meu Jogo 1", "Aventura", "Descreva aqui o seu primeiro jogo.", "Conte a história em poucas palavras.", 0x2563eb, 0x172554, "", ""},
    {"Meu Jogo 2", "Ação", "Descreva aqui o seu segundo jogo.", "O que ele tem de especial?", 0x7c3aed, 0x2e1065, "", ""},
    {"Meu Jogo 3", "Corrida", "Descreva aqui o seu terceiro jogo.", "Quantas pistas ou fases ele tem?", 0x0d9488, 0x083344, "", ""},
    {"Meu Jogo 4", "Puzzle", "Descreva aqui o seu quarto jogo.", "Qual é o desafio?", 0xdb2777, 0x4a044e, "", ""},
};
#define NGAMES ((int)(sizeof(games) / sizeof(games[0])))

static uint32_t cv[W * H];
static FT_Face f80, f44, f30, f24;

// ====== Desenho ======
static uint32_t mix(uint32_t a, uint32_t b, int t) // t: 0..255
{
    int r = (((a >> 16) & 255) * (255 - t) + ((b >> 16) & 255) * t) / 255;
    int g = (((a >> 8) & 255) * (255 - t) + ((b >> 8) & 255) * t) / 255;
    int bl = ((a & 255) * (255 - t) + (b & 255) * t) / 255;
    return (r << 16) | (g << 8) | bl;
}
static void px(int x, int y, uint32_t c, int a)
{
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    cv[y * W + x] = a >= 255 ? c : mix(cv[y * W + x], c, a);
}
// Retângulo com cantos arredondados e degradê vertical
static void box(int x, int y, int w, int h, int r, uint32_t top, uint32_t bot, int alpha = 255)
{
    for (int j = 0; j < h; j++) {
        uint32_t c = mix(top, bot, h > 1 ? j * 255 / (h - 1) : 0);
        for (int i = 0; i < w; i++) {
            float dx = i < r ? r - i - 0.5f : (i >= w - r ? i - (w - r) + 0.5f : 0);
            float dy = j < r ? r - j - 0.5f : (j >= h - r ? j - (h - r) + 0.5f : 0);
            int a = alpha;
            if (dx > 0 && dy > 0) {
                float cover = r - sqrtf(dx * dx + dy * dy) + 0.5f;
                if (cover <= 0) continue;
                if (cover < 1) a = (int)(a * cover);
            }
            px(x + i, y + j, c, a);
        }
    }
}
static void disc(int cx, int cy, int r, uint32_t c, int alpha = 255)
{
    box(cx - r, cy - r, r * 2, r * 2, r, c, c, alpha);
}
// Lua crescente
static void moon(int cx, int cy, int r, uint32_t c, int alpha = 255)
{
    for (int y = -r - 1; y <= r + 1; y++)
        for (int x = -r - 1; x <= r + 1; x++) {
            float a = r - sqrtf((float)(x * x + y * y)) + 0.5f;
            float ox = x - r * 0.45f, oy = y + r * 0.30f;
            float b = sqrtf(ox * ox + oy * oy) - r * 0.85f + 0.5f;
            if (a <= 0 || b <= 0) continue;
            if (a > 1) a = 1;
            if (b > 1) b = 1;
            px(cx + x, cy + y, c, (int)(alpha * a * b));
        }
}
static unsigned nextChar(const char *&s) // UTF-8 (acentos)
{
    unsigned char c = *s++;
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : (c >= 0xE0 ? 2 : 1);
    unsigned u = c & (0x3F >> n);
    while (n-- && *s) u = (u << 6) | (*s++ & 0x3F);
    return u;
}
static int textWidth(FT_Face f, const char *s)
{
    int w = 0;
    while (*s)
        if (!FT_Load_Char(f, nextChar(s), FT_LOAD_DEFAULT)) w += f->glyph->advance.x >> 6;
    return w;
}
static void text(FT_Face f, const char *s, int x, int y, uint32_t c)
{
    while (*s) {
        if (FT_Load_Char(f, nextChar(s), FT_LOAD_RENDER)) continue;
        FT_GlyphSlot g = f->glyph;
        for (unsigned j = 0; j < g->bitmap.rows; j++)
            for (unsigned i = 0; i < g->bitmap.width; i++)
                px(x + g->bitmap_left + i, y - g->bitmap_top + j, c,
                   (unsigned char)g->bitmap.buffer[j * g->bitmap.pitch + i]);
        x += g->advance.x >> 6;
    }
}

// ====== Estado ======
enum { HOME, GAMES, FAVS, CONFIG, NPAGES };
static const char *pageName[NPAGES] = {"Início", "Jogos", "Favoritos", "Configurações"};
static int page = HOME, sel = 0, inMenu = 0, detail = -1;
static bool fav[NGAMES];

static int listGames(int *out)
{
    int n = 0;
    for (int i = 0; i < NGAMES; i++)
        if (page != FAVS || fav[i]) out[n++] = i;
    return n;
}

// ====== Telas ======
static void card(int g, int x, int y, int w, int h, bool on)
{
    if (on) {
        box(x - 16, y - 16, w + 32, h + 32, 30, 0x3b82f6, 0x3b82f6, 55);
        box(x - 7, y - 7, w + 14, h + 14, 24, 0x7dd3fc, 0x60a5fa);
    }
    box(x, y, w, h, 18, 0x121b2f, 0x121b2f);
    int ch = h - 100;
    box(x + 8, y + 8, w - 16, ch, 14, games[g].top, games[g].bottom);
    moon(x + w / 2, y + 8 + ch / 2, ch / 4, 0xffffff, 215);
    disc(x + 46, y + 40, 3, 0xffffff, 200);
    disc(x + w - 60, y + 70, 4, 0xffffff, 150);
    disc(x + w - 100, y + ch - 20, 3, 0xffffff, 170);
    if (fav[g]) {
        box(x + w - 132, y + 20, 112, 36, 18, 0x0b1222, 0x0b1222, 210);
        text(f24, "Favorito", x + w - 123, y + 46, 0xfacc15);
    }
    text(f30, games[g].name, x + 22, y + h - 54, 0xffffff);
    text(f24, games[g].genre, x + 22, y + h - 20, 0x8ea0c0);
}

static void hint(int &x, const char *btn, const char *what)
{
    int bw = textWidth(f24, btn) + 30;
    box(x, 1006, bw, 40, 20, 0x25324d, 0x25324d);
    text(f24, btn, x + 15, 1034, 0xffffff);
    x += bw + 12;
    text(f24, what, x, 1034, 0x8ea0c0);
    x += textWidth(f24, what) + 40;
}

static void draw()
{
    box(0, 0, W, H, 0, 0x0a1020, 0x070b16);
    // Menu lateral
    box(0, 0, 390, H, 0, 0x0e1628, 0x0b1120);
    box(390, 0, 2, H, 0, 0x202d47, 0x202d47);
    moon(88, 98, 36, 0x93c5fd);
    text(f44, "MOON", 142, 98, 0xffffff);
    text(f30, "STORE", 144, 132, 0x60a5fa);
    for (int i = 0; i < NPAGES; i++) {
        int y = 230 + i * 92;
        bool cur = i == page;
        if (inMenu && cur) box(30, y - 4, 330, 76, 20, 0x7dd3fc, 0x60a5fa);
        if (cur) box(34, y, 322, 68, 17, 0x2563eb, 0x1d4ed8);
        disc(72, y + 34, 7, cur ? 0xffffff : 0x52658a);
        text(f30, pageName[i], 104, y + 45, cur ? 0xffffff : 0x9fb0ce);
    }
    disc(62, 1004, 8, 0x34d399);
    text(f24, "Versão 1.0", 86, 1012, 0x647897);

    const int X = 450;
    int list[NGAMES], n = listGames(list);

    if (detail >= 0) {
        const Game &g = games[detail];
        box(X, 90, 560, 840, 30, g.top, g.bottom);
        moon(X + 280, 500, 140, 0xffffff, 220);
        disc(X + 90, 200, 5, 0xffffff);
        disc(X + 470, 320, 4, 0xffffff, 180);
        disc(X + 420, 780, 6, 0xffffff, 150);
        text(f24, "PLAYSTATION 4", 1090, 160, 0x60a5fa);
        text(f80, g.name, 1086, 260, 0xffffff);
        box(1090, 300, textWidth(f24, g.genre) + 40, 48, 24, 0x1b2845, 0x1b2845);
        text(f24, g.genre, 1110, 333, 0xbfdbfe);
        text(f30, g.line1, 1090, 430, 0xd5deee);
        text(f30, g.line2, 1090, 480, 0x8ea0c0);
        box(1090, 560, 420, 90, 22, 0x3b82f6, 0x1d4ed8);
        text(f30, "Baixar e Instalar (X)", 1090 + (420 - textWidth(f30, "Baixar e Instalar (X)")) / 2, 616, 0xffffff);
        if (fav[detail]) text(f24, "Está nos seus favoritos", 1090, 710, 0xfacc15);
    } else if (page == HOME) {
        text(f24, "BEM-VINDO À", X, 80, 0x60a5fa);
        text(f44, "MOON STORE", X, 132, 0xffffff);
        box(1640, 70, 220, 54, 27, 0x132238, 0x132238);
        disc(1672, 97, 8, 0x34d399);
        text(f24, "PS4 pronto", 1694, 106, 0xcbd5e1);
        // Banner
        box(X, 170, 1410, 390, 30, 0x1c3f7a, 0x2b1a55);
        for (int i = 0; i < 46; i++)
            disc(1120 + (i * 137) % 720, 190 + (i * 89) % 350, 1 + i % 3, 0xffffff, 70 + (i * 37) % 150);
        disc(1600, 365, 150, 0x93c5fd, 28);
        disc(1600, 365, 118, 0x93c5fd, 34);
        moon(1600, 365, 96, 0xe0f2fe);
        box(X + 50, 205, textWidth(f24, "DESTAQUE") + 40, 46, 10, 0x3b82f6, 0x2563eb);
        text(f24, "DESTAQUE", X + 70, 237, 0xffffff);
        text(f80, "Sua próxima aventura", X + 46, 355, 0xffffff);
        text(f80, "começa aqui.", X + 46, 450, 0x93c5fd);
        text(f30, "Explore os jogos feitos para o seu PlayStation 4.", X + 50, 520, 0xcbd5e1);
        text(f44, "Jogos de PS4", X, 635, 0xffffff);
        for (int i = 0; i < n && i < 4; i++)
            card(list[i], X + i * 360, 670, 330, 300, !inMenu && sel == i);
    } else if (page == CONFIG) {
        text(f44, "Configurações", X, 132, 0xffffff);
        box(X, 190, 1410, 330, 26, 0x121b2f, 0x0f172a);
        moon(X + 140, 355, 80, 0x93c5fd);
        text(f44, "Moon Store 1.0", X + 290, 300, 0xffffff);
        text(f30, "Loja feita para homebrew e jogos próprios.", X + 290, 370, 0xcbd5e1);
        text(f30, "Os favoritos valem enquanto o app estiver aberto.", X + 290, 420, 0x8ea0c0);
    } else {
        text(f44, page == FAVS ? "Favoritos" : "Todos os jogos", X, 132, 0xffffff);
        if (!n) {
            moon(1150, 470, 90, 0x334155);
            text(f30, "Nenhum favorito ainda.", 990, 640, 0xcbd5e1);
            text(f24, "Escolha um jogo e aperte QUADRADO.", 955, 690, 0x8ea0c0);
        }
        for (int i = 0; i < n; i++)
            card(list[i], X + (i % 4) * 360, 190 + (i / 4) * 390, 330, 360, !inMenu && sel == i);
    }

    int hx = 450;
    if (detail >= 0) {
        hint(hx, "O", "Voltar");
        hint(hx, "QUADRADO", "Favoritar");
    } else {
        hint(hx, "DIRECIONAL", "Navegar");
        hint(hx, "X", "Abrir");
        hint(hx, "QUADRADO", "Favoritar");
        hint(hx, "L1 / R1", "Trocar aba");
    }
}

// ====== Controle ======
enum { K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8, K_OK = 16, K_BACK = 32, K_FAV = 64, K_PREV = 128, K_NEXT = 256 };


static void installPkg(const char *url) {
#ifdef __ORBIS__
    if (!url || !url[0]) return;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(12800);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (connect(s, (struct sockaddr*)&addr, sizeof(addr)) < 0) { close(s); return; }
    char body[512];
    snprintf(body, sizeof(body), "{\"type\":\"direct\",\"packages\":[\"%s\"]}", url);
    char req[1024];
    snprintf(req, sizeof(req),
        "POST /api/install HTTP/1.1\r\n"
        "Host: 127.0.0.1:12800\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n\r\n%s",
        (int)strlen(body), body);
    send(s, req, strlen(req), 0);
    close(s);
#endif
}

static void input(int k)
{
    int list[NGAMES], n = listGames(list);
    if (detail >= 0) {
        if (k & K_BACK) detail = -1;
        if ((k & K_OK) && games[detail].url && games[detail].url[0]) installPkg(games[detail].url);
        if (k & K_FAV) fav[detail >= 0 ? detail : list[sel]] ^= true;
    } else {
        if (k & K_PREV) { page = (page + NPAGES - 1) % NPAGES; sel = 0; }
        if (k & K_NEXT) { page = (page + 1) % NPAGES; sel = 0; }
        n = listGames(list);
        if (page == CONFIG || !n) inMenu = 1;
        if (inMenu) {
            if ((k & K_UP) && page > 0) { page--; sel = 0; }
            if ((k & K_DOWN) && page < NPAGES - 1) { page++; sel = 0; }
            n = listGames(list);
            if ((k & (K_RIGHT | K_OK)) && page != CONFIG && n) inMenu = 0;
        } else {
            if (k & K_LEFT) { if (sel % 4 == 0) inMenu = 1; else sel--; }
            if ((k & K_RIGHT) && sel < n - 1) sel++;
            if ((k & K_UP) && sel >= 4) sel -= 4;
            if ((k & K_DOWN) && sel + 4 < n) sel += 4;
            if (k & K_BACK) inMenu = 1;
            if (k & K_OK) detail = list[sel];
            if (k & K_FAV) fav[list[sel]] ^= true;
        }
    }
    n = listGames(list);
    if (sel >= n) sel = n ? n - 1 : 0;
    if (page == CONFIG || !n) inMenu = 1;
}

#ifdef PREVIEW
static void save(const char *p)
{
    draw();
    FILE *o = fopen(p, "wb");
    fprintf(o, "P6 %d %d 255\n", W, H);
    for (int i = 0; i < W * H; i++) { fputc(cv[i] >> 16, o); fputc(cv[i] >> 8, o); fputc(cv[i], o); }
    fclose(o);
}
int main(int, char **argv)
{
    FT_Library lib;
    FT_Init_FreeType(&lib);
    FT_Face *faces[4] = {&f80, &f44, &f30, &f24};
    int sizes[4] = {80, 44, 30, 24};
    for (int i = 0; i < 4; i++) { if (FT_New_Face(lib, argv[1], 0, faces[i])) return 1; FT_Set_Pixel_Sizes(*faces[i], 0, sizes[i]); }
    save("p1.ppm");
    input(K_OK); save("p2.ppm");
    input(K_FAV); input(K_BACK); input(K_NEXT); input(K_RIGHT); save("p3.ppm");
    input(K_NEXT); save("p4.ppm");
    input(K_FAV); save("p5.ppm");
    input(K_NEXT); save("p6.ppm");
    return 0;
}
#else
int main()
{
    setvbuf(stdout, NULL, _IONBF, 0);
    auto scene = new Scene2D(W, H, 4);
    if (!scene->Init(0xC000000, 2)) for (;;);
    const char *font = "/app0/assets/fonts/Gontserrat-Regular.ttf";
    if (!scene->InitFont(&f80, font, 80) || !scene->InitFont(&f44, font, 44) ||
        !scene->InitFont(&f30, font, 30) || !scene->InitFont(&f24, font, 24)) for (;;);

    int user = 0, pad = -1;
    scePadInit();
    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&user);
    pad = scePadOpen(user, 0, 0, NULL);

    int frame = 0, dirty = 2;
    unsigned before = 0;
    draw();
    for (;;) {
        OrbisPadData data;
        memset(&data, 0, sizeof(data));
        if (pad >= 0 && scePadReadState(pad, &data) == 0) {
            unsigned now = data.buttons;
            // o analógico esquerdo também navega
            if (data.leftStick.x < 60) now |= ORBIS_PAD_BUTTON_LEFT;
            if (data.leftStick.x > 196) now |= ORBIS_PAD_BUTTON_RIGHT;
            if (data.leftStick.y < 60) now |= ORBIS_PAD_BUTTON_UP;
            if (data.leftStick.y > 196) now |= ORBIS_PAD_BUTTON_DOWN;
            if (!data.connected) now = 0;
            unsigned hit = now & ~before;
            before = now;
            int k = 0;
            if (hit & ORBIS_PAD_BUTTON_UP) k |= K_UP;
            if (hit & ORBIS_PAD_BUTTON_DOWN) k |= K_DOWN;
            if (hit & ORBIS_PAD_BUTTON_LEFT) k |= K_LEFT;
            if (hit & ORBIS_PAD_BUTTON_RIGHT) k |= K_RIGHT;
            if (hit & ORBIS_PAD_BUTTON_CROSS) k |= K_OK;
            if (hit & ORBIS_PAD_BUTTON_CIRCLE) k |= K_BACK;
            if (hit & ORBIS_PAD_BUTTON_SQUARE) k |= K_FAV;
            if (hit & ORBIS_PAD_BUTTON_L1) k |= K_PREV;
            if (hit & ORBIS_PAD_BUTTON_R1) k |= K_NEXT;
            if (k) { input(k); draw(); dirty = 2; }
        }
        if (dirty) { // copia a tela para os dois buffers
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    uint32_t c = cv[y * W + x];
                    Color col = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
                    scene->DrawPixel(x, y, col);
                }
            dirty--;
        }
        scene->SubmitFlip(frame);
        scene->FrameWait(frame);
        scene->FrameBufferSwap();
        frame++;
    }
}
#endif
