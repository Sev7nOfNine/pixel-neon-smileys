// Pixel Neon Smileys : une fenetre a smileys pour Windows. Tous les emojis de Windows en couleurs, une recherche
// en francais, des preferes et des combos, dans la fenetre neon de Pixel Neon Lab (Win32, D3D11, Dear ImGui).
// Les emojis sont dessines par DirectWrite + Direct2D (les vrais emojis Fluent de Windows 11), dans une
// planche que ImGui affiche comme des images. Mel & Ada.
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <d3d11.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl.h>
#include <string>
#include <vector>
#include <span>
#include <unordered_map>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <atomic>
#include <mutex>
#include <ctime>
#include <array>
#include <deque>
#include <condition_variable>
#include "imgui.h"
#include "imgui_internal.h"   // ClearActiveID, pour coller dans un champ actif
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

using Microsoft::WRL::ComPtr;

#define PNS_VERSION "1.0.1"

namespace {

// La langue de la fenetre
int g_langue = 0;      // 0 = auto (la langue de Windows), 1 = francais, 2 = anglais
bool g_en = false;     // ce qui s'affiche
const char* T(const char* fr, const char* en) { return g_en ? en : fr; }

struct EmojiDef {
    const char* emoji;
    const char* label;     // le nom CLDR en francais
    const char* mots;      // les mots-cles CLDR en francais
    const char* peaux[5];  // les cinq couleurs de peau, vides si l'emoji n'en a pas
};
#include "emojis_fr.inc"
#include "emojis_en.inc"   // {nom, mots-cles}, meme ordre
static_assert(std::size(EMOJIS_EN) == std::size(EMOJIS));
const char* NomEmoji(int i) { return g_en ? EMOJIS_EN[i][0] : EMOJIS[i].label; }
const char* MotsEmoji(int i) { return g_en ? EMOJIS_EN[i][1] : EMOJIS[i].mots; }

// Le dictionnaire Belter, entier : le mot, sa nature, son sens anglais, son sens francais
struct MotBelter { const char* belter; const char* nature; const char* en; const char* fr; };
#include "belter_fr.inc"
const int NB_EMOJIS = int(std::size(EMOJIS));

const char* const FAMILLES[] = {"VISAGES", "COEURS", "PERSONNES", "ANIMAUX", "NOURRITURE",
                                "VOYAGES", "ACTIVITÉS", "OBJETS", "SYMBOLES", "DRAPEAUX"};
const char* const FAMILLES_EN[] = {"SMILEYS", "HEARTS", "PEOPLE", "ANIMALS", "FOOD",
                                   "TRAVEL", "ACTIVITIES", "OBJECTS", "SYMBOLS", "FLAGS"};

// Quelques noms courts en plus des noms CLDR : la recherche les connait, et DERNIER les montre.
struct NomAhk { const char* emoji; const char* noms; };
const NomAhk NOMS_AHK[] = {
    {"🔥", "feu"}, {"☕", "café"}, {"😂", "lol"}, {"❤️", "coeur"}, {"🥰", "love"}, {"😭", "cry"},
    {"🤖", "robot"}, {"👽", "alien"}, {"😴", "dodo"}, {"🤫", "chut"}, {"👀", "yeux"}, {"🫂", "hug"},
    {"💋", "kiss"}, {"🖖", "spock"}, {"🥹", "larme"}, {"🧠", "cerveau"}, {"♾️", "infini"}, {"🤭", "oops"},
};

// Les combos de depart : aucun, chacun cree les siens
struct Combo { const char* nom; std::vector<const char*> montre; const char* texte; };
const std::vector<Combo> COMBOS;

const char* const PREFERES_DEFAUT = "😀|😂|🥰|😍|😘|😅|😮|😭|❤️|🔥|👍|🙏|🎉|✨|☕|🤔";
const wchar_t* const APP_MUTEX = L"Local\\PixelNeonSmileysApp";
const wchar_t* const APP_CLASS = L"PixelNeonSmileys";
const wchar_t* const RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* const RUN_NAME = L"Pixel Neon Smileys";
const int BASE_WIDTH = 520, BASE_HEIGHT = 760;   // zone client, en pixels a 96 DPI
const UINT WM_TRAY = WM_APP + 1;
const UINT WM_QUITTER = WM_APP + 2;

HWND g_hwnd = nullptr;
HWND g_cible = nullptr;          // la fenetre ou l'on ecrivait : les emojis y vont
std::wstring g_dir, g_dataDir, g_ini;
ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
UINT g_resizeW = 0, g_resizeH = 0;
NOTIFYICONDATAW g_tray{};
UINT g_taskbarCreated = 0;
HICON g_iconBig = nullptr, g_iconSmall = nullptr;

bool g_topmost = false;
bool g_autostart = false;
bool g_reglages = false;
bool g_morsePage = false;        // la page MORSE (traduire, etageres)
int g_theme = 0, g_pendingTheme = -1;
bool g_pendingResize = false;
float g_uiScale = 1.0f;
float g_wantClientH = 0;
ImFont* g_font = nullptr;

int g_fois = 1;                  // x1, x3, x5
int g_famille = 0;
int g_peau = 0;                  // 0 = jaune, 1 a 5 = les peaux
char g_recherche[128] = "";
std::vector<std::string> g_preferes;
std::string g_dernier, g_dernierNom;

// ---------- Petites aides ----------

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// Les reglages en UTF-16 : sans BOM, Windows ecrirait l'ini en ANSI et les emojis deviendraient des « ? ».
void PreparerIni() {
    if (GetFileAttributesW(g_ini.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    HANDLE f = CreateFileW(g_ini.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    const WORD bom = 0xFEFF;
    DWORD ecrit = 0;
    WriteFile(f, &bom, sizeof(bom), &ecrit, nullptr);
    CloseHandle(f);
}
std::wstring LireTexte(const wchar_t* cle, const wchar_t* defaut) {
    std::wstring buf(4096, L'\0');
    const DWORD n = GetPrivateProfileStringW(L"general", cle, defaut, buf.data(), DWORD(buf.size()), g_ini.c_str());
    buf.resize(n);
    return buf;
}
void EcrireTexte(const wchar_t* cle, const std::wstring& v) { WritePrivateProfileStringW(L"general", cle, v.c_str(), g_ini.c_str()); }
int LireNombre(const wchar_t* cle, int defaut) { return GetPrivateProfileIntW(L"general", cle, defaut, g_ini.c_str()); }
void EcrireNombre(const wchar_t* cle, int v) { EcrireTexte(cle, std::to_wstring(v)); }

std::vector<std::string> Couper(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t debut = 0;
    while (debut <= s.size()) {
        const size_t fin = s.find(sep, debut);
        std::string morceau = s.substr(debut, fin == std::string::npos ? std::string::npos : fin - debut);
        if (!morceau.empty()) out.push_back(morceau);
        if (fin == std::string::npos) break;
        debut = fin + 1;
    }
    return out;
}

void SauverPreferes() {
    std::string s;
    for (const auto& p : g_preferes) s += (s.empty() ? "" : "|") + p;
    EcrireTexte(L"preferes", Wide(s));
}

// ---------- Recherche en francais : sans accents, sans majuscules, oe pour œ ----------

std::string Plier(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = c;
        size_t n = 1;
        if (c >= 0xF0 && i + 3 < s.size()) { cp = ((c & 7u) << 18) | ((s[i + 1] & 0x3Fu) << 12) | ((s[i + 2] & 0x3Fu) << 6) | (s[i + 3] & 0x3Fu); n = 4; }
        else if (c >= 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0Fu) << 12) | ((s[i + 1] & 0x3Fu) << 6) | (s[i + 2] & 0x3Fu); n = 3; }
        else if (c >= 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1Fu) << 6) | (s[i + 1] & 0x3Fu); n = 2; }
        const char* r = nullptr;
        switch (cp) {
        case 0xE0: case 0xE1: case 0xE2: case 0xE4: case 0xC0: case 0xC1: case 0xC2: case 0xC4: r = "a"; break;
        case 0xE9: case 0xE8: case 0xEA: case 0xEB: case 0xC9: case 0xC8: case 0xCA: case 0xCB: r = "e"; break;
        case 0xEE: case 0xEF: case 0xED: case 0xCE: case 0xCF: r = "i"; break;
        case 0xF4: case 0xF6: case 0xF3: case 0xD4: case 0xD6: r = "o"; break;
        case 0xF9: case 0xFB: case 0xFC: case 0xFA: case 0xD9: case 0xDB: case 0xDC: r = "u"; break;
        case 0xE7: case 0xC7: r = "c"; break;
        case 0xF1: case 0xD1: r = "n"; break;
        case 0xFF: r = "y"; break;
        case 0x153: case 0x152: r = "oe"; break;
        case 0xE6: case 0xC6: r = "ae"; break;
        case 0x2019: r = "'"; break;
        }
        if (r) out += r;
        else if (cp < 0x80) out += char(std::tolower(int(cp)));
        else out.append(s, i, n);
        i += n;
    }
    return out;
}

struct Index { std::string label, mots, noms, court; };
std::vector<Index> g_index;   // un par emoji, deja plie
std::unordered_map<std::string, int> g_parEmoji;

int g_indexVersion = 0;   // change avec la langue : les recherches gardees en memoire se refont

void PreparerIndex() {
    ++g_indexVersion;
    g_index.assign(NB_EMOJIS, {});
    for (int i = 0; i < NB_EMOJIS; ++i) {
        g_index[i].label = " " + Plier(NomEmoji(i));
        g_index[i].mots = " " + Plier(MotsEmoji(i));
        g_parEmoji[EMOJIS[i].emoji] = i;
    }
    if (g_en) return;   // les noms de son script sont en francais
    for (const auto& n : NOMS_AHK) {
        auto it = g_parEmoji.find(n.emoji);
        if (it == g_parEmoji.end()) continue;
        g_index[it->second].noms = " " + Plier(n.noms) + " ";
        g_index[it->second].court = Couper(n.noms, ' ').front();
    }
}

// Un mot cherche commence-t-il un mot de la meule ? (la meule commence par une espace)
bool DebutDeMot(const std::string& meule, const std::string& mot) { return meule.find(" " + mot) != std::string::npos; }

// La recherche : des virgules entre les idees (« coeur, chat, café »), des espaces entre les mots d'une idee.
std::vector<int> ChercherVraiment(const std::string& requete);

// La recherche ne se refait que quand la requete change : avant, elle tournait a chaque image,
// plusieurs fois par image
std::vector<int> Chercher(const std::string& requete) {
    static std::unordered_map<std::string, std::vector<int>> memo;
    static int version = 0;
    if (version != g_indexVersion) { memo.clear(); version = g_indexVersion; }
    auto it = memo.find(requete);
    if (it != memo.end()) return it->second;
    if (memo.size() > 16) memo.clear();
    return memo[requete] = ChercherVraiment(requete);
}

std::vector<int> ChercherVraiment(const std::string& requete) {
    std::vector<std::pair<int, int>> trouves;   // score, indice
    std::vector<char> deja(size_t(NB_EMOJIS), 0);
    for (const std::string& idee : Couper(Plier(requete), ',')) {
        const std::vector<std::string> mots = Couper(idee, ' ');
        if (mots.empty()) continue;
        for (int i = 0; i < NB_EMOJIS; ++i) {
            if (deja[size_t(i)]) continue;
            const Index& x = g_index[size_t(i)];
            int score = 0;
            bool ok = true;
            for (const std::string& m : mots) {
                if (m == EMOJIS[i].emoji) score += 0;
                else if (x.noms.find(" " + m + " ") != std::string::npos) score += 0;
                else if (x.label.rfind(" " + m, 0) == 0) score += 1;
                else if (DebutDeMot(x.noms, m)) score += 1;
                else if (DebutDeMot(x.label, m)) score += 2;
                else if (DebutDeMot(x.mots, m)) score += 3;
                else { ok = false; break; }
            }
            if (ok) { trouves.push_back({score, i}); deja[size_t(i)] = 1; }
        }
    }
    std::stable_sort(trouves.begin(), trouves.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<int> out;
    out.reserve(trouves.size());
    for (auto& t : trouves) out.push_back(t.second);
    return out;
}

// L'emoji dans la peau choisie dans REGLAGES (s'il en a)
std::string AvecPeau(const std::string& e) {
    if (g_peau <= 0) return e;
    auto it = g_parEmoji.find(e);
    if (it == g_parEmoji.end()) return e;
    const char* p = EMOJIS[it->second].peaux[g_peau - 1];
    return (p && *p) ? std::string(p) : e;
}

std::string NomDe(const std::string& e) {
    auto it = g_parEmoji.find(e);
    if (it == g_parEmoji.end()) return {};
    return g_index[size_t(it->second)].court.empty() ? std::string(NomEmoji(it->second)) : g_index[size_t(it->second)].court;
}

// ---------- La planche : chaque emoji dessine une fois par Windows, en couleurs ----------

struct Planche {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> bmp;
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<IDWriteTextFormat> fmt;
    ComPtr<ID2D1SolidColorBrush> encre;
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
    int cell = 0, cols = 0, utilisees = 0;
    std::unordered_map<std::string, int> places;
    std::vector<uint8_t> pixels;
} g_planche;

bool PlancheInit() {
    auto& p = g_planche;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&p.wic)))) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, p.d2d.GetAddressOf()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(p.dw.GetAddressOf())))) return false;
    return true;
}

// Un emoji dans une image carree de taille px, en BGRA alpha droit (pour la planche et pour l'icone)
bool DessinerEmoji(const std::wstring& e, int px, IWICBitmap* bmp, ID2D1RenderTarget* rt, IDWriteTextFormat* fmt,
                   ID2D1SolidColorBrush* encre, std::vector<uint8_t>& out) {
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    rt->DrawText(e.c_str(), UINT32(e.size()), fmt, D2D1::RectF(0, 0, float(px), float(px)), encre,
                 D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    if (FAILED(rt->EndDraw())) return false;
    WICRect r{0, 0, px, px};
    ComPtr<IWICBitmapLock> lock;
    if (FAILED(bmp->Lock(&r, WICBitmapLockRead, &lock))) return false;
    UINT stride = 0, taille = 0;
    BYTE* src = nullptr;
    lock->GetStride(&stride);
    lock->GetDataPointer(&taille, &src);
    out.assign(size_t(px) * px * 4, 0);
    for (int y = 0; y < px; ++y) {
        for (int x = 0; x < px; ++x) {
            const BYTE* s = src + size_t(y) * stride + size_t(x) * 4;
            uint8_t* d = out.data() + (size_t(y) * px + x) * 4;
            const int a = s[3];
            if (!a) continue;
            // Direct2D donne de l'alpha premultiplie ; ImGui melange en alpha droit
            d[0] = uint8_t(std::min(255, s[0] * 255 / a));
            d[1] = uint8_t(std::min(255, s[1] * 255 / a));
            d[2] = uint8_t(std::min(255, s[2] * 255 / a));
            d[3] = uint8_t(a);
        }
    }
    return true;
}

bool PreparerDessinAvec(IWICImagingFactory* wic, ID2D1Factory* d2d, IDWriteFactory* dw, int px, ComPtr<IWICBitmap>& bmp,
                        ComPtr<ID2D1RenderTarget>& rt, ComPtr<IDWriteTextFormat>& fmt, ComPtr<ID2D1SolidColorBrush>& encre) {
    struct { IWICImagingFactory* wic; ID2D1Factory* d2d; IDWriteFactory* dw; } p{wic, d2d, dw};
    bmp.Reset(); rt.Reset(); fmt.Reset(); encre.Reset();
    if (FAILED(p.wic->CreateBitmap(UINT(px), UINT(px), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp))) return false;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    if (FAILED(p.d2d->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt))) return false;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    // Le glyphe d'un emoji deborde un peu de son corps : 0,86 le garde entier dans sa case
    if (FAILED(p.dw->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                      DWRITE_FONT_STRETCH_NORMAL, px * 0.86f, L"fr-fr", &fmt))) return false;
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &encre));
}

bool PreparerDessin(int px, ComPtr<IWICBitmap>& bmp, ComPtr<ID2D1RenderTarget>& rt, ComPtr<IDWriteTextFormat>& fmt,
                    ComPtr<ID2D1SolidColorBrush>& encre) {
    return PreparerDessinAvec(g_planche.wic.Get(), g_planche.d2d.Get(), g_planche.dw.Get(), px, bmp, rt, fmt, encre);
}

// ---------- Le fil de dessin (04/12/2026) ----------
// Windows met quelques millisecondes a dessiner un emoji en couleurs. Sur le fil de la fenetre, une
// recherche qui en montrait trente figeait tout (130 a 280 ms par lettre tapee, mesure). Un fil a part les
// dessine : ceux qu'on voit d'abord, puis tous les autres en avance. La fenetre ne fait que les poser.
std::mutex g_dessinMutex;
std::condition_variable g_dessinCv;
std::deque<std::string> g_aDessiner;
std::unordered_map<std::string, int> g_demandes;                    // deja dans la file (pour la taille en cours)
std::unordered_map<std::string, std::vector<uint8_t>> g_dessines;   // prets a poser
int g_dessinCell = 0;
bool g_dessinFin = false;

DWORD WINAPI FilDessin(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw.GetAddressOf()));
    ComPtr<IWICBitmap> bmp;
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<IDWriteTextFormat> fmt;
    ComPtr<ID2D1SolidColorBrush> encre;
    int cell = 0;
    for (;;) {
        std::string e;
        int c;
        {
            std::unique_lock<std::mutex> lock(g_dessinMutex);
            g_dessinCv.wait(lock, [] { return g_dessinFin || !g_aDessiner.empty(); });
            if (g_dessinFin) break;
            e = std::move(g_aDessiner.front());
            g_aDessiner.pop_front();
            c = g_dessinCell;
        }
        if (c != cell) {
            cell = c;
            if (!wic || !d2d || !dw || !PreparerDessinAvec(wic.Get(), d2d.Get(), dw.Get(), cell, bmp, rt, fmt, encre)) { cell = 0; continue; }
        }
        std::vector<uint8_t> px;
        if (!DessinerEmoji(Wide(e), cell, bmp.Get(), rt.Get(), fmt.Get(), encre.Get(), px)) px.assign(size_t(cell) * cell * 4, 0);
        std::lock_guard<std::mutex> lock(g_dessinMutex);
        if (c == g_dessinCell) g_dessines[e] = std::move(px);
    }
    CoUninitialize();
    return 0;
}

// Demande un emoji au fil : devant la file s'il est a l'ecran, derriere s'il est prepare en avance
void DemanderDessin(const std::string& e, bool urgent) {
    std::lock_guard<std::mutex> lock(g_dessinMutex);
    if (g_demandes.count(e)) {
        if (urgent) {   // deja dans la file en avance : on le fait passer devant
            auto it = std::find(g_aDessiner.begin(), g_aDessiner.end(), e);
            if (it != g_aDessiner.end() && it != g_aDessiner.begin()) { g_aDessiner.erase(it); g_aDessiner.push_front(e); }
        }
        return;
    }
    g_demandes[e] = 1;
    if (urgent) g_aDessiner.push_front(e);
    else g_aDessiner.push_back(e);
    g_dessinCv.notify_one();
}

// Tous les emojis, dans la peau choisie, demandes en avance
void Prechauffer() {
    for (int i = 0; i < NB_EMOJIS; ++i) {
        const std::string e = AvecPeau(EMOJIS[i].emoji);
        if (!g_planche.places.count(e)) DemanderDessin(e, false);
    }
}

// La planche a la taille d'un emoji a l'ecran : nette, jamais etiree. Refaite si l'echelle change.
void PlancheConstruire(int cell) {
    auto& p = g_planche;
    p.places.clear();
    p.utilisees = 0;
    p.cell = cell;
    {
        std::lock_guard<std::mutex> lock(g_dessinMutex);
        g_dessinCell = cell;
        g_aDessiner.clear();
        g_demandes.clear();
        g_dessines.clear();
    }
    p.tex.Reset();
    p.srv.Reset();
    p.cols = int(std::ceil(std::sqrt(double(NB_EMOJIS + 600))));   // tous les emojis, leurs peaux, les combos
    while (p.cols * cell > 16384) --p.cols;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = d.Height = UINT(p.cols * cell);
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    std::vector<uint8_t> vide(size_t(d.Width) * d.Height * 4, 0);
    D3D11_SUBRESOURCE_DATA init{vide.data(), d.Width * 4, 0};
    if (FAILED(g_device->CreateTexture2D(&d, &init, &p.tex))) return;
    g_device->CreateShaderResourceView(p.tex.Get(), nullptr, &p.srv);
    Prechauffer();   // le fil de dessin les prepare tous en avance
}

// Les coordonnees de l'emoji dans la planche ; dessine a la premiere demande
bool Uv(const std::string& e, ImVec2& uv0, ImVec2& uv1) {
    auto& p = g_planche;
    if (!p.srv) return false;
    auto it = p.places.find(e);
    int place;
    if (it != p.places.end()) {
        place = it->second;
    } else {
        if (p.utilisees >= p.cols * p.cols) return false;
        // Dessine par le fil de dessin : pret, on le pose ; sinon on le demande, il arrive a une image suivante
        {
            std::lock_guard<std::mutex> lock(g_dessinMutex);
            auto pret = g_dessines.find(e);
            if (pret != g_dessines.end()) {
                p.pixels = std::move(pret->second);
                g_dessines.erase(pret);
            } else {
                p.pixels.clear();
            }
        }
        if (p.pixels.size() != size_t(p.cell) * p.cell * 4) { DemanderDessin(e, true); return false; }
        place = p.utilisees++;
        const UINT x = UINT((place % p.cols) * p.cell), y = UINT((place / p.cols) * p.cell);
        const D3D11_BOX box{x, y, 0, x + UINT(p.cell), y + UINT(p.cell), 1};
        g_context->UpdateSubresource(p.tex.Get(), 0, &box, p.pixels.data(), UINT(p.cell * 4), 0);
        p.places[e] = place;
    }
    const float side = float(p.cols * p.cell);
    uv0 = ImVec2(float((place % p.cols) * p.cell) / side, float((place / p.cols) * p.cell) / side);
    uv1 = ImVec2(uv0.x + p.cell / side, uv0.y + p.cell / side);
    return true;
}

void DessinerImage(ImDrawList* dl, const std::string& e, ImVec2 a, float taille) {
    ImVec2 uv0, uv1;
    if (!Uv(e, uv0, uv1)) return;
    dl->AddImage(ImTextureRef(ImTextureID(reinterpret_cast<intptr_t>(g_planche.srv.Get()))), a,
                 ImVec2(a.x + taille, a.y + taille), uv0, uv1);
}

// ---------- Taper dans la fenetre ou l'on ecrit ----------

bool FenetreDuSysteme(HWND h) {
    wchar_t cls[96] = {};
    GetClassNameW(h, cls, 96);
    static const wchar_t* const systeme[] = {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland", L"Windows.UI.Core.CoreWindow", L"Progman", L"WorkerW",
        L"XamlExplorerHostIslandWindow", L"ForegroundStaging", L"MultitaskingViewFrame", L"TaskListThumbnailWnd",
        L"#32768"};
    for (const wchar_t* s : systeme) if (wcscmp(cls, s) == 0) return true;
    return false;
}

void CALLBACK SurPremierPlan(HWINEVENTHOOK, DWORD, HWND h, LONG, LONG, DWORD, DWORD) {
    if (h && h != g_hwnd && IsWindowVisible(h) && !FenetreDuSysteme(h)) g_cible = h;
}

// La fenetre prend le clavier, pour taper dans un champ. Windows refuse parfois : on s'accroche alors
// un instant a la fenetre qui l'a
void PrendreClavier() {
    const HWND devant = GetForegroundWindow();
    if (devant == g_hwnd) return;
    SetForegroundWindow(g_hwnd);
    if (GetForegroundWindow() == g_hwnd || !devant) return;
    const DWORD autre = GetWindowThreadProcessId(devant, nullptr), moi = GetCurrentThreadId();
    if (autre == moi || !AttachThreadInput(moi, autre, TRUE)) return;
    SetForegroundWindow(g_hwnd);
    SetFocus(g_hwnd);
    AttachThreadInput(moi, autre, FALSE);
}

// Rend la main a sa fenetre et y tape le texte, comme si elle l'avait ecrit (caracteres Unicode)
void Taper(const std::string& texte) {
    HWND t = g_cible;
    if (!t || !IsWindow(t) || texte.empty()) return;
    if (IsIconic(t)) ShowWindow(t, SW_RESTORE);
    SetForegroundWindow(t);
    for (int i = 0; i < 25 && GetForegroundWindow() != t; ++i) Sleep(10);
    const std::wstring w = Wide(texte);
    std::vector<INPUT> in;
    in.reserve(w.size() * 2);
    for (wchar_t c : w) {
        INPUT k{};
        k.type = INPUT_KEYBOARD;
        k.ki.wScan = c;
        k.ki.dwFlags = KEYEVENTF_UNICODE;
        in.push_back(k);
        k.ki.dwFlags |= KEYEVENTF_KEYUP;
        in.push_back(k);
    }
    SendInput(UINT(in.size()), in.data(), sizeof(INPUT));
}

void Envoyer(const std::string& emoji) {
    const std::string e = AvecPeau(emoji);
    std::string texte;
    for (int i = 0; i < g_fois; ++i) texte += e;
    g_dernier = e;
    g_dernierNom = NomDe(emoji);
    Taper(texte);
}

// ---------- Les raccourcis, comme son script AHK ----------
// Un crochet clavier bas niveau, sur son propre fil : il garde les derniers caracteres tapes. A une fin de mot
// (espace, Entree, ponctuation : les memes que AHK), si ce qui precede est un raccourci, il efface le raccourci
// et tape son texte, puis la fin de mot. Sans majuscules, et seulement au debut d'un mot, comme AHK.
// Tant que le script AHK importe (SCRIPT_AHK) tourne, les miens attendent : sinon chaque raccourci partirait deux fois.

const wchar_t* const SCRIPT_AHK = L"";
const ULONG_PTR MARQUE = 0x504E5321;   // nos propres touches : le crochet les laisse passer sans les lire
const UINT WM_ENVOI = WM_APP + 10;     // sur le fil du crochet : un remplacement a taper

struct Segment { bool emoji; std::string s; };
struct Raccourci { std::string abbr, texte; std::vector<Segment> segs; };
std::vector<Raccourci> g_raccourcis;                       // fil principal : la liste montree et sauvee
std::unordered_map<std::string, std::string> g_abbrParEmoji;  // pour les bulles : 🔥 -> /feu
std::mutex g_tableMutex;
std::vector<std::pair<std::wstring, std::wstring>> g_table;   // fil du crochet : raccourci en minuscules, texte
std::atomic<bool> g_rActifs{true}, g_ahkTourne{false}, g_ignorerAhk{false};
std::atomic<HWND> g_fenetreApp{nullptr};
DWORD g_filCrochet = 0;
std::wstring g_tape;                                       // fil du crochet seulement
bool g_sauvegardeFaite = false;
char g_rAbbr[64] = "";
char g_rTexte[1024] = "";
bool g_focusAbbr = false;
int g_rEdition = -1;          // le raccourci qu'on modifie (-1 : on en ajoute un)
char g_rFiltre[64] = "";      // chercher dans la liste

wchar_t Minuscule(wchar_t c) { return wchar_t(reinterpret_cast<ULONG_PTR>(CharLowerW(reinterpret_cast<LPWSTR>(ULONG_PTR(c))))); }
std::wstring Minuscules(std::wstring s) { for (auto& c : s) c = Minuscule(c); return s; }
bool FinDeMot(wchar_t c) { return c && wcschr(L"-()[]{}':;\"/\\,.?!\n\t ", c) != nullptr; }

// Decoupe un texte en morceaux : les emojis (dessines par la planche) et le reste (la police)
std::vector<Segment> Decouper(const std::string& s) {
    std::vector<Segment> out;
    std::string texte;
    for (size_t i = 0; i < s.size();) {
        size_t trouve = 0;
        if (static_cast<unsigned char>(s[i]) >= 0xC2) {
            for (size_t len = std::min<size_t>(40, s.size() - i); len >= 2; --len) {
                if (g_parEmoji.count(s.substr(i, len))) { trouve = len; break; }
            }
        }
        if (trouve) {
            if (!texte.empty()) { out.push_back({false, texte}); texte.clear(); }
            out.push_back({true, s.substr(i, trouve)});
            i += trouve;
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        texte += s.substr(i, n);
        i += n;
    }
    if (!texte.empty()) out.push_back({false, texte});
    return out;
}

std::string LireFichier(const std::wstring& chemin) {
    HANDLE f = CreateFileW(chemin.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    std::string out;
    char buf[65536];
    DWORD lu = 0;
    while (ReadFile(f, buf, sizeof(buf), &lu, nullptr) && lu) out.append(buf, lu);
    CloseHandle(f);
    if (out.size() >= 3 && out.compare(0, 3, "\xEF\xBB\xBF") == 0) out.erase(0, 3);
    return out;
}

// Les lignes « ::abbr::texte », celles de son script ou du notre. Dans son script, « ␣; » commence un
// commentaire (ses kaomojis en ont) ; dans le notre, le texte va jusqu'au bout de la ligne.
std::vector<std::pair<std::string, std::string>> LireLignes(const std::string& t, bool depuisAhk) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t debut = 0;
    while (debut < t.size()) {
        size_t fin = t.find('\n', debut);
        if (fin == std::string::npos) fin = t.size();
        std::string l = t.substr(debut, fin - debut);
        debut = fin + 1;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t a = l.find_first_not_of(" \t");
        if (a == std::string::npos) continue;
        l.erase(0, a);
        if (depuisAhk && l.rfind("#HotIf", 0) == 0) break;   // la suite de son script n'est plus des raccourcis
        if (l.rfind("::", 0) != 0) continue;
        const size_t sep = l.find("::", 2);
        if (sep == std::string::npos || sep == 2) continue;
        std::string abbr = l.substr(2, sep - 2), texte = l.substr(sep + 2);
        if (depuisAhk) {
            for (const char* c : {" ;", "\t;"}) {
                const size_t p = texte.find(c);
                if (p != std::string::npos) texte.resize(p);
            }
        }
        while (!texte.empty() && (texte.back() == ' ' || texte.back() == '\t')) texte.pop_back();
        // `n et `t : les sauts de ligne et tabulations, comme AHK
        for (size_t p = 0; (p = texte.find('`', p)) != std::string::npos; ++p) {
            if (p + 1 < texte.size() && texte[p + 1] == 'n') texte.replace(p, 2, "\n");
            else if (p + 1 < texte.size() && texte[p + 1] == 't') texte.replace(p, 2, "\t");
        }
        if (!texte.empty()) out.push_back({abbr, texte});
    }
    return out;
}

std::wstring FichierRaccourcis() { return g_dataDir + L"\\raccourcis.txt"; }

// Les combos marchent aussi au clavier :
// « /nom » tape le combo « nom ». Ses raccourcis passent avant.
std::vector<std::pair<std::string, std::string>> g_combosClavier;   // fil principal : « /nom », texte
std::string CleDeCombo(const std::string& nom) { return "/" + nom; }
// Un nom de combo sans barre ni ponctuation autour : « /rdn » -> « rdn »
std::string NomDeCombo(std::string nom) {
    auto bruit = [](char c) { return c > 0 && c < 0x7F && !isalnum(static_cast<unsigned char>(c)); };
    while (!nom.empty() && bruit(nom.front())) nom.erase(0, 1);
    while (!nom.empty() && bruit(nom.back())) nom.pop_back();
    return nom;
}

void PublierTable() {
    std::vector<std::pair<std::wstring, std::wstring>> t;
    g_abbrParEmoji.clear();
    for (auto& r : g_raccourcis) {
        t.push_back({Minuscules(Wide(r.abbr)), Wide(r.texte)});
        r.segs = Decouper(r.texte);
        if (!g_abbrParEmoji.count(r.texte)) g_abbrParEmoji[r.texte] = r.abbr;
    }
    for (const auto& [cle, texte] : g_combosClavier) {
        const std::wstring c = Minuscules(Wide(cle));
        if (std::none_of(t.begin(), t.end(), [&](const auto& p) { return p.first == c; })) t.push_back({c, Wide(texte)});
    }
    std::lock_guard<std::mutex> lock(g_tableMutex);
    g_table = std::move(t);
}

void SauverRaccourcis() {
    const std::wstring chemin = FichierRaccourcis();
    // Une copie horodatee avant la premiere ecriture de la session (rien ne se perd)
    if (!g_sauvegardeFaite && GetFileAttributesW(chemin.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring dossier = g_dataDir + L"\\_sauvegardes";
        CreateDirectoryW(dossier.c_str(), nullptr);
        wchar_t date[32];
        const time_t now = time(nullptr);
        tm t{};
        localtime_s(&t, &now);
        wcsftime(date, 32, L"%Y-%m-%d_%H%M", &t);
        CopyFileW(chemin.c_str(), (dossier + L"\\raccourcis.txt.AVANT-" + date).c_str(), FALSE);
        g_sauvegardeFaite = true;
    }
    std::string t = T("; Pixel Neon Smileys : les raccourcis, une ligne par raccourci, comme dans AHK.\r\n",
                      "; Pixel Neon Smileys: shortcuts, one per line, AHK style.\r\n");
    for (const auto& r : g_raccourcis) {
        std::string texte = r.texte;
        for (size_t p = 0; (p = texte.find('\n', p)) != std::string::npos;) texte.replace(p, 1, "`n");
        t += "::" + r.abbr + "::" + texte + "\r\n";
    }
    HANDLE f = CreateFileW(chemin.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD ecrit = 0;
    WriteFile(f, t.data(), DWORD(t.size()), &ecrit, nullptr);
    CloseHandle(f);
}

// Au premier lancement, tous les raccourcis de son script entrent dans l'app, au caractere pres
void ChargerRaccourcis() {
    g_raccourcis.clear();
    const bool existe = GetFileAttributesW(FichierRaccourcis().c_str()) != INVALID_FILE_ATTRIBUTES;
    const auto lignes = existe ? LireLignes(LireFichier(FichierRaccourcis()), false) : LireLignes(LireFichier(SCRIPT_AHK), true);
    for (const auto& [a, t] : lignes) g_raccourcis.push_back({a, t, {}});
    if (!existe && !g_raccourcis.empty()) SauverRaccourcis();
    PublierTable();
}

void AjouterRaccourci(const std::string& abbr, const std::string& texte) {
    if (abbr.empty() || texte.empty()) return;
    const std::wstring cle = Minuscules(Wide(abbr));
    auto it = std::find_if(g_raccourcis.begin(), g_raccourcis.end(), [&](const Raccourci& r) { return Minuscules(Wide(r.abbr)) == cle; });
    if (it != g_raccourcis.end()) it->texte = texte;   // le meme raccourci : on change son texte
    else g_raccourcis.push_back({abbr, texte, {}});
    SauverRaccourcis();
    PublierTable();
}

// Modifier un raccourci deja la : son nom, son texte, ou les deux. Si le nouveau nom existait deja ailleurs, celui-ci prend sa place.
void ModifierRaccourci(size_t i, const std::string& abbr, const std::string& texte) {
    if (i >= g_raccourcis.size() || abbr.empty() || texte.empty()) return;
    g_raccourcis[i].abbr = abbr;
    g_raccourcis[i].texte = texte;
    const std::wstring cle = Minuscules(Wide(abbr));
    for (size_t j = g_raccourcis.size(); j-- > 0;) {
        if (j != i && Minuscules(Wide(g_raccourcis[j].abbr)) == cle) g_raccourcis.erase(g_raccourcis.begin() + ptrdiff_t(j));
    }
    SauverRaccourcis();
    PublierTable();
}

void RetirerRaccourci(size_t i) {
    if (i >= g_raccourcis.size()) return;
    g_raccourcis.erase(g_raccourcis.begin() + ptrdiff_t(i));
    SauverRaccourcis();
    PublierTable();
}

// ---------- Les combos : a elle aussi, a ajouter, modifier, retirer ----------
// combos.txt, meme forme que les raccourcis : « ::nom::texte ». Les emojis du bouton viennent du texte.
struct ComboV { std::string nom, texte; std::vector<std::string> montre; };
std::vector<ComboV> g_combos;
bool g_combosSauvegarde = false;
int g_cEdition = -1;
char g_cNom[64] = "";
char g_cTexte[1024] = "";

std::wstring FichierCombos() { return g_dataDir + L"\\combos.txt"; }

void PreparerCombo(ComboV& c) {
    c.montre.clear();
    for (const Segment& s : Decouper(c.texte)) if (s.emoji && c.montre.size() < 6) c.montre.push_back(s.s);
}

void SauverCombos() {
    const std::wstring chemin = FichierCombos();
    if (!g_combosSauvegarde && GetFileAttributesW(chemin.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring dossier = g_dataDir + L"\\_sauvegardes";
        CreateDirectoryW(dossier.c_str(), nullptr);
        wchar_t date[32];
        const time_t now = time(nullptr);
        tm t{};
        localtime_s(&t, &now);
        wcsftime(date, 32, L"%Y-%m-%d_%H%M", &t);
        CopyFileW(chemin.c_str(), (dossier + L"\\combos.txt.AVANT-" + date).c_str(), FALSE);
        g_combosSauvegarde = true;
    }
    std::string t = T("; Pixel Neon Smileys : les combos, « ::nom::texte ».\r\n", "; Pixel Neon Smileys: combos, \"::name::text\".\r\n");
    for (const auto& c : g_combos) t += "::" + c.nom + "::" + c.texte + "\r\n";
    HANDLE f = CreateFileW(chemin.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD ecrit = 0;
    WriteFile(f, t.data(), DWORD(t.size()), &ecrit, nullptr);
    CloseHandle(f);
}

// Les combos pour le crochet clavier et les champs
void PublierCombos() {
    g_combosClavier.clear();
    for (const auto& c : g_combos) g_combosClavier.push_back({CleDeCombo(c.nom), c.texte});
    PublierTable();
}

void ChargerCombos() {
    g_combos.clear();
    if (GetFileAttributesW(FichierCombos().c_str()) != INVALID_FILE_ATTRIBUTES) {
        bool nettoye = false;
        for (const auto& [n, t] : LireLignes(LireFichier(FichierCombos()), false)) {
            const std::string propre = NomDeCombo(n);
            if (propre.empty()) { g_combos.push_back({n, t, {}}); continue; }   // que de la ponctuation : on n'y touche pas
            nettoye |= propre != n;
            g_combos.push_back({propre, t, {}});
        }
        if (nettoye) SauverCombos();   // une copie dans _sauvegardes d'abord
    } else {
        for (const Combo& c : COMBOS) g_combos.push_back({c.nom, c.texte, {}});
        SauverCombos();
    }
    for (auto& c : g_combos) PreparerCombo(c);
    PublierCombos();
}

void EnregistrerCombo(int i, const std::string& nomTape, const std::string& texte) {
    const std::string nom = NomDeCombo(nomTape);
    if (nom.empty() || texte.empty()) return;
    if (i >= 0 && i < int(g_combos.size())) { g_combos[size_t(i)].nom = nom; g_combos[size_t(i)].texte = texte; PreparerCombo(g_combos[size_t(i)]); }
    else { g_combos.push_back({nom, texte, {}}); PreparerCombo(g_combos.back()); }
    SauverCombos();
    PublierCombos();
}

void RetirerCombo(int i) {
    if (i < 0 || i >= int(g_combos.size())) return;
    g_combos.erase(g_combos.begin() + i);
    SauverCombos();
    PublierCombos();
}

// Son script tourne-t-il ? (sa fenetre cachee d'AutoHotkey porte le chemin du script)
BOOL CALLBACK ChercherAhk(HWND h, LPARAM lp) {
    wchar_t cls[32] = {};
    GetClassNameW(h, cls, 32);
    if (wcscmp(cls, L"AutoHotkey") != 0) return TRUE;
    wchar_t titre[600] = {};
    GetWindowTextW(h, titre, 600);
    if (SCRIPT_AHK[0] && wcsstr(titre, SCRIPT_AHK)) { *reinterpret_cast<bool*>(lp) = true; return FALSE; }
    return TRUE;
}
void VerifierAhk() {
    bool tourne = false;
    EnumWindows(ChercherAhk, reinterpret_cast<LPARAM>(&tourne));
    g_ahkTourne = tourne && !g_ignorerAhk;
}

struct Envoi { int effacer; std::wstring texte; WORD finVk; wchar_t finChar; };

void AjouterTouche(std::vector<INPUT>& in, WORD vk, wchar_t c) {
    INPUT k{};
    k.type = INPUT_KEYBOARD;
    k.ki.wVk = vk;
    k.ki.wScan = vk ? 0 : c;
    k.ki.dwFlags = vk ? 0 : KEYEVENTF_UNICODE;
    k.ki.dwExtraInfo = MARQUE;
    in.push_back(k);
    k.ki.dwFlags |= KEYEVENTF_KEYUP;
    in.push_back(k);
}

void TaperRemplacement(const Envoi& e) {
    std::vector<INPUT> in;
    for (int i = 0; i < e.effacer; ++i) AjouterTouche(in, VK_BACK, 0);
    for (wchar_t c : e.texte) {
        if (c == L'\n') AjouterTouche(in, VK_RETURN, 0);
        else AjouterTouche(in, 0, c);
    }
    if (e.finVk) AjouterTouche(in, e.finVk, 0);
    else if (e.finChar) AjouterTouche(in, 0, e.finChar);
    if (!in.empty()) SendInput(UINT(in.size()), in.data(), sizeof(INPUT));
}

// ---------- Les accents ^ et ¨ dans l'appli Claude (son script du 01/11/2026, repris le 03/12/2026) ----------
// L'appli Claude perd la touche morte ^. Comme son script : la touche ^ attend la lettre suivante (3 s)
// et tape directement ê, â, î... ; ^ puis espace = ^ ; ^^ = ^^ ; une autre lettre = ^ et la lettre.
// Maj+^ fait pareil avec ¨. Ailleurs que dans Claude, rien ne change.
const wchar_t* const PAIRES_CIRC = L"aâeêiîoôuûAÂEÊIÎOÔUÛ";
const wchar_t* const PAIRES_TREMA = L"aäeëiïoöuüyÿAÄEËIÏOÖUÜ";
wchar_t g_accent = 0;                 // la touche morte qui attend, fil du crochet
UINT_PTR g_minuterieAccent = 0;
std::atomic<bool> g_accentsPartout{false};   // --accents-partout : pour les essais, dans toutes les fenetres
// Eteinte : l'appli Claude fait de nouveau ses accents seule (öôùèé, script et app
// fermes). Elle se rallume avec accents_claude=1 dans settings.ini si le bug revient.
std::atomic<bool> g_accentsClaude{false};
std::wstring g_journalAccents;               // et leur journal

bool EstClaude(HWND fg) {
    static HWND derniere = nullptr;
    static bool reponse = false;
    if (fg == derniere) return reponse;
    derniere = fg;
    reponse = false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t chemin[MAX_PATH];
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, chemin, &n)) {
            const wchar_t* f = wcsrchr(chemin, L'\\');
            reponse = f && _wcsicmp(f + 1, L"claude.exe") == 0;
        }
        CloseHandle(p);
    }
    return reponse;
}

// L'accent est decide : on tape le texte, puis la touche qui a suivi si ce n'etait pas une lettre
void AccentFini(const std::wstring& texte, WORD vkApres) {
    if (g_minuterieAccent) { KillTimer(nullptr, g_minuterieAccent); g_minuterieAccent = 0; }
    g_accent = 0;
    if (g_accentsPartout && !g_journalAccents.empty()) {
        const std::string l = Utf8(texte) + "\n";
        HANDLE f = CreateFileW(g_journalAccents.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) { DWORD e = 0; WriteFile(f, l.data(), DWORD(l.size()), &e, nullptr); CloseHandle(f); }
    }
    PostThreadMessageW(GetCurrentThreadId(), WM_ENVOI, 0, reinterpret_cast<LPARAM>(new Envoi{0, texte, vkApres, 0}));
}

LRESULT CALLBACK CrochetClavier(int code, WPARAM wp, LPARAM lp) {
    if (code != HC_ACTION || (wp != WM_KEYDOWN && wp != WM_SYSKEYDOWN)) return CallNextHookEx(nullptr, code, wp, lp);
    const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
    if (k->dwExtraInfo == MARQUE) return CallNextHookEx(nullptr, code, wp, lp);
    const HWND fg = GetForegroundWindow();
    static HWND dernierFg = nullptr;   // une autre fenetre : on repart de zero, comme AHK
    if (fg != dernierFg) {
        g_tape.clear();
        dernierFg = fg;
        if (g_accent) { if (g_minuterieAccent) KillTimer(nullptr, g_minuterieAccent); g_minuterieAccent = 0; g_accent = 0; }
    }
    // Les accents de l'appli Claude, seulement si son script ne le fait plus
    if (!g_ahkTourne && fg != g_fenetreApp.load() && (g_accentsPartout || (g_accentsClaude && EstClaude(fg)))) {
        const DWORD vkA = k->vkCode;
        const HKL hkl = GetKeyboardLayout(GetWindowThreadProcessId(fg, nullptr));
        const bool chapeau = k->scanCode == 0x1A || vkA == MapVirtualKeyExW(0x1A, MAPVK_VSC_TO_VK, hkl);
        const bool modif = vkA == VK_SHIFT || vkA == VK_LSHIFT || vkA == VK_RSHIFT || vkA == VK_CONTROL || vkA == VK_LCONTROL ||
                           vkA == VK_RCONTROL || vkA == VK_MENU || vkA == VK_LMENU || vkA == VK_RMENU || vkA == VK_CAPITAL ||
                           vkA == VK_LWIN || vkA == VK_RWIN;
        const bool maj = GetAsyncKeyState(VK_SHIFT) < 0;
        const bool autreModif = GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_MENU) < 0;
        if (g_accent && !modif) {
            const wchar_t seul = g_accent;
            if (chapeau) { AccentFini(std::wstring(2, seul), 0); return 1; }   // ^^, comme d'habitude
            BYTE etat[256] = {};
            if (maj) etat[VK_SHIFT] = 0x80;
            wchar_t buf[8] = {};
            const int n = autreModif ? 0 : ToUnicodeEx(vkA, k->scanCode, etat, buf, 8, 0x4, hkl);
            if (n == 1) {
                const wchar_t* paires = seul == L'^' ? PAIRES_CIRC : PAIRES_TREMA;
                const wchar_t* p = wcschr(paires, buf[0]);
                if (p && (p - paires) % 2 == 0) AccentFini(std::wstring(1, p[1]), 0);
                else if (buf[0] == L' ') AccentFini(std::wstring(1, seul), 0);
                else AccentFini(std::wstring(1, seul) + buf[0], 0);
                return 1;
            }
            AccentFini(std::wstring(1, seul), WORD(vkA));   // une fleche, Entree... : le ^ puis la touche
            return 1;
        }
        if (chapeau && !autreModif) {
            g_accent = maj ? L'¨' : L'^';
            g_minuterieAccent = SetTimer(nullptr, 0, 3000, nullptr);
            return 1;
        }
    }
    if (!g_rActifs || g_ahkTourne || fg == g_fenetreApp.load()) { g_tape.clear(); return CallNextHookEx(nullptr, code, wp, lp); }
    const DWORD vk = k->vkCode;
    switch (vk) {
    case VK_BACK:
        if (!g_tape.empty()) g_tape.pop_back();
        return CallNextHookEx(nullptr, code, wp, lp);
    case VK_ESCAPE: case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_HOME: case VK_END:
    case VK_PRIOR: case VK_NEXT: case VK_DELETE: case VK_INSERT:
        g_tape.clear();
        return CallNextHookEx(nullptr, code, wp, lp);
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU: case VK_CAPITAL: case VK_LWIN: case VK_RWIN:
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    const bool altgr = GetAsyncKeyState(VK_RMENU) < 0;
    const bool ctrl = GetAsyncKeyState(VK_CONTROL) < 0, alt = GetAsyncKeyState(VK_MENU) < 0;
    const bool win = GetAsyncKeyState(VK_LWIN) < 0 || GetAsyncKeyState(VK_RWIN) < 0;
    if (((ctrl || alt) && !altgr) || win) { g_tape.clear(); return CallNextHookEx(nullptr, code, wp, lp); }
    wchar_t c = 0;
    if (vk == VK_RETURN) c = L'\n';
    else if (vk == VK_TAB) c = L'\t';
    else if (vk == VK_PACKET) c = wchar_t(k->scanCode);   // du texte envoye par un autre programme
    else {
        BYTE etat[256] = {};
        if (GetAsyncKeyState(VK_SHIFT) < 0) etat[VK_SHIFT] = 0x80;
        if (altgr) etat[VK_CONTROL] = etat[VK_LCONTROL] = etat[VK_MENU] = etat[VK_RMENU] = 0x80;
        wchar_t buf[8] = {};
        // 0x4 : sans toucher a l'etat du clavier
        const int n = ToUnicodeEx(vk, k->scanCode, etat, buf, 8, 0x4, GetKeyboardLayout(GetWindowThreadProcessId(fg, nullptr)));
        if (n != 1) return CallNextHookEx(nullptr, code, wp, lp);
        c = buf[0];
    }
    c = Minuscule(c);
    if (FinDeMot(c)) {
        std::lock_guard<std::mutex> lock(g_tableMutex);
        // Le plus long raccourci qui finit le texte tape, au debut d'un mot
        auto trouver = [](const std::wstring& tape, size_t& longueur) {
            size_t meilleur = SIZE_MAX;
            longueur = 0;
            for (size_t i = 0; i < g_table.size(); ++i) {
                const std::wstring& a = g_table[i].first;
                if (a.size() > tape.size() || a.size() <= longueur) continue;
                const size_t avant = tape.size() - a.size();
                if (tape.compare(avant, a.size(), a) != 0) continue;
                if (avant && !FinDeMot(tape[avant - 1])) continue;
                meilleur = i;
                longueur = a.size();
            }
            return meilleur;
        };
        size_t longueur = 0;
        size_t meilleur = trouver(g_tape, longueur);
        int fois = 1;
        // Un nombre apres un raccourci le repete : /feu10 = dix 🔥.
        // Un raccourci qui existe deja avec ce nombre (/feu3) passe avant.
        if (meilleur == SIZE_MAX) {
            size_t chiffres = 0;
            while (chiffres < 2 && chiffres < g_tape.size() && g_tape[g_tape.size() - 1 - chiffres] >= L'0' &&
                   g_tape[g_tape.size() - 1 - chiffres] <= L'9') ++chiffres;
            if (chiffres) {
                const int n = _wtoi(g_tape.substr(g_tape.size() - chiffres).c_str());
                size_t l = 0;
                const size_t i = trouver(g_tape.substr(0, g_tape.size() - chiffres), l);
                if (i != SIZE_MAX && n >= 1) { meilleur = i; longueur = l + chiffres; fois = n; }
            }
        }
        if (meilleur != SIZE_MAX) {
            std::wstring texte;
            for (int f = 0; f < fois; ++f) texte += g_table[meilleur].second;
            auto* e = new Envoi{int(longueur), texte,
                                WORD(vk == VK_RETURN || vk == VK_TAB ? vk : 0), vk == VK_PACKET ? wchar_t(k->scanCode) : c};
            if (!e->finVk && vk != VK_PACKET) {   // la vraie fin de mot, avec sa majuscule si elle en avait une
                BYTE etat[256] = {};
                if (GetAsyncKeyState(VK_SHIFT) < 0) etat[VK_SHIFT] = 0x80;
                if (altgr) etat[VK_CONTROL] = etat[VK_LCONTROL] = etat[VK_MENU] = etat[VK_RMENU] = 0x80;
                wchar_t buf[8] = {};
                if (ToUnicodeEx(vk, k->scanCode, etat, buf, 8, 0x4, GetKeyboardLayout(GetWindowThreadProcessId(fg, nullptr))) == 1) e->finChar = buf[0];
            }
            g_tape.clear();
            PostThreadMessageW(GetCurrentThreadId(), WM_ENVOI, 0, reinterpret_cast<LPARAM>(e));
            return 1;   // la fin de mot repart apres le remplacement
        }
    }
    g_tape.push_back(c);
    if (g_tape.size() > 80) g_tape.erase(0, g_tape.size() - 80);
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK CrochetSouris(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN)) g_tape.clear();
    return CallNextHookEx(nullptr, code, wp, lp);
}

DWORD WINAPI FilCrochets(LPVOID) {
    MSG m;
    PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);   // la file de messages du fil
    HHOOK clavier = SetWindowsHookExW(WH_KEYBOARD_LL, CrochetClavier, GetModuleHandleW(nullptr), 0);
    HHOOK souris = SetWindowsHookExW(WH_MOUSE_LL, CrochetSouris, GetModuleHandleW(nullptr), 0);
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_ENVOI) {
            auto* e = reinterpret_cast<Envoi*>(m.lParam);
            TaperRemplacement(*e);
            delete e;
        } else if (m.message == WM_TIMER && g_accent) {   // 3 s sans lettre : le ^ tout seul, comme son script
            AccentFini(std::wstring(1, g_accent), 0);
        }
    }
    if (clavier) UnhookWindowsHookEx(clavier);
    if (souris) UnhookWindowsHookEx(souris);
    return 0;
}

// ---------- Fenetre D3D ----------

void CreateRenderTarget() {
    ID3D11Texture2D* back = nullptr;
    g_swap->GetBuffer(0, IID_PPV_ARGS(&back));
    g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
    back->Release();
}
void CleanupRenderTarget() {
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
}
bool CreateDeviceD3D(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                               &sd, &g_swap, &g_device, &got, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED)
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                           &sd, &g_swap, &g_device, &got, &g_context);
    if (hr != S_OK) return false;
    CreateRenderTarget();
    return true;
}
void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_swap) { g_swap->Release(); g_swap = nullptr; }
    if (g_context) { g_context->Release(); g_context = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}

// ---------- Les themes de Steady Frame, au caractere pres ----------

ImU32 U32(unsigned rgb, int a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }
ImVec4 Col(unsigned rgb, float a = 1.0f) {
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}

struct Theme {
    const char* name;
    unsigned bg, panel, panelHi, panelAct;
    unsigned title, section;
    unsigned accent, check;
    unsigned warn, ok;
    unsigned text, dim, border, borderLt;
    unsigned graph, caption, frame;
    bool light;
};

const Theme THEMES[] = {
    {"EXPANSE", 0x101418, 0x161B22, 0x1D242D, 0x232C37, 0x5FD7FF, 0x6E7681, 0x5FD7FF, 0x5FD7FF, 0xE8A23A, 0xE87722,
     0xC9D1D9, 0x6E7681, 0x2A3038, 0x22282F, 0x0C1013, 0x0D1114, 0x5FD7FF, false},
    {"NEON", 0x15122B, 0x241F45, 0x2C2650, 0x3A2350, 0xFF5FB8, 0x4FF0D8, 0x4FF0D8, 0x4FF0D8, 0xFFC257, 0x4FF0D8,
     0xE9E4F7, 0xA79FC4, 0xA1468A, 0x2C2650, 0x08071A, 0x15122B, 0xFF5FB8, false},
    {"LCARS", 0x000000, 0x0E0B12, 0x1B1622, 0x272030, 0xFF9900, 0x9A7FA8, 0xFF9900, 0xCC99CC, 0xFF6633, 0x9999FF,
     0xFFCC99, 0x9A7FA8, 0x6E4E70, 0x261C2C, 0x050407, 0x000000, 0xFF9900, false},
    {"BORG", 0x050805, 0x0B120B, 0x112011, 0x172B17, 0x39FF6A, 0x4F7A58, 0x39FF6A, 0x39FF6A, 0xD9C83F, 0x39FF6A,
     0xB8F5C4, 0x4F7A58, 0x1F4A2A, 0x132613, 0x030503, 0x050805, 0x39FF6A, false},
    {"SLATE", 0x2E3440, 0x3B4252, 0x434C5E, 0x4C566A, 0x88C0D0, 0x88C0D0, 0x88C0D0, 0xA3BE8C, 0xEBCB8B, 0xA3BE8C,
     0xECEFF4, 0x9AA3B5, 0x4C566A, 0x3E4656, 0x272C36, 0x2E3440, 0x88C0D0, false},
    {"SOFT", 0xD9D6CF, 0xE4E1DA, 0xCFCBC2, 0xC4BFB5, 0xB4532A, 0x7A5A9A, 0xB4532A, 0xB4532A, 0xA87A1E, 0xB4532A,
     0x2A2824, 0x6E6A62, 0xB3AEA4, 0xC9C5BC, 0xE4E1DA, 0xD9D6CF, 0xB4532A, true},
    {"DAYLIGHT", 0xF4F6F8, 0xFFFFFF, 0xE8EDF2, 0xDCE4EC, 0x0A7BD6, 0x0A7BD6, 0x0A7BD6, 0x0A7BD6, 0xC8561A, 0x1F9D4C,
     0x1D2733, 0x6B7785, 0xC9D2DC, 0xE3E8EE, 0xFFFFFF, 0xF4F6F8, 0x0A7BD6, true},
};

unsigned C_BG, C_PANEL, C_PANEL_HI, C_PANEL_ACT, C_CYAN, C_CHECK, C_MCRN, C_GREEN;
unsigned C_TEXT, C_DIM, C_BORDER, C_BORDER_LT, C_TITLE, C_SECTION;

void ApplyTheme(float scale) {
    scale *= g_uiScale;
    ImGuiStyle fresh;
    ImGuiStyle& st = ImGui::GetStyle();
    st = fresh;
    st.WindowRounding = 3.0f; st.ChildRounding = 3.0f; st.FrameRounding = 2.0f; st.PopupRounding = 3.0f;
    st.ScrollbarRounding = 2.0f; st.GrabRounding = 2.0f;
    st.WindowBorderSize = 0.0f; st.ChildBorderSize = 1.0f; st.FrameBorderSize = 1.0f; st.PopupBorderSize = 1.0f;
    st.WindowPadding = ImVec2(12, 12); st.FramePadding = ImVec2(8, 5); st.ItemSpacing = ImVec2(8, 7);
    st.ItemInnerSpacing = ImVec2(6, 6); st.ScrollbarSize = 10.0f; st.GrabMinSize = 8.0f;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = Col(C_TEXT);
    c[ImGuiCol_TextDisabled] = Col(C_DIM);
    c[ImGuiCol_WindowBg] = Col(C_BG);
    c[ImGuiCol_ChildBg] = Col(C_BG);
    c[ImGuiCol_PopupBg] = Col(C_PANEL, 0.98f);
    c[ImGuiCol_Border] = Col(C_BORDER);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = Col(C_PANEL);
    c[ImGuiCol_FrameBgHovered] = Col(C_PANEL_HI);
    c[ImGuiCol_FrameBgActive] = Col(C_PANEL_ACT);
    c[ImGuiCol_ScrollbarBg] = Col(C_BG);
    c[ImGuiCol_ScrollbarGrab] = Col(C_PANEL_HI);
    c[ImGuiCol_ScrollbarGrabHovered] = Col(C_PANEL_ACT);
    c[ImGuiCol_ScrollbarGrabActive] = Col(C_BORDER);
    c[ImGuiCol_CheckMark] = Col(C_CHECK);
    c[ImGuiCol_InputTextCursor] = Col(C_TEXT);
    c[ImGuiCol_NavCursor] = Col(C_CYAN, 0.6f);
    c[ImGuiCol_SliderGrab] = Col(C_CYAN, 0.85f);
    c[ImGuiCol_SliderGrabActive] = Col(C_CYAN);
    c[ImGuiCol_Button] = Col(C_PANEL_HI);
    c[ImGuiCol_ButtonHovered] = Col(C_PANEL_ACT);
    c[ImGuiCol_ButtonActive] = Col(C_BORDER);
    c[ImGuiCol_Header] = Col(C_PANEL_HI);
    c[ImGuiCol_HeaderHovered] = Col(C_PANEL_ACT);
    c[ImGuiCol_HeaderActive] = Col(C_BORDER);
    c[ImGuiCol_Separator] = Col(C_BORDER);
    c[ImGuiCol_TextSelectedBg] = Col(C_CYAN, 0.25f);
    st.ScaleAllSizes(scale);
    st.FontScaleDpi = scale;
}

// L'icone suit le theme, comme Steady Frame : ressources 10 a 16, meme ordre que THEMES
void IconeDuTheme() {
    if (!g_hwnd) return;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    const WORD id = WORD(10 + g_theme);
    auto charger = [&](int cx, int cy) { return static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(id), IMAGE_ICON, cx, cy, LR_SHARED)); };
    g_iconBig = charger(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    g_iconSmall = charger(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, LPARAM(g_iconBig));
    SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, LPARAM(g_iconSmall));
    SetClassLongPtrW(g_hwnd, GCLP_HICON, LONG_PTR(g_iconBig));
    SetClassLongPtrW(g_hwnd, GCLP_HICONSM, LONG_PTR(g_iconSmall));
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(g_hwnd, IID_PPV_ARGS(&store)))) {
        PROPVARIANT v;
        const std::wstring icone = std::wstring(exe) + L",-" + std::to_wstring(id);
        const std::wstring relance = L"\"" + std::wstring(exe) + L"\"";
        if (SUCCEEDED(InitPropVariantFromString(L"PixelNeonSmileys.App", &v))) { store->SetValue(PKEY_AppUserModel_ID, v); PropVariantClear(&v); }
        if (SUCCEEDED(InitPropVariantFromString(relance.c_str(), &v))) { store->SetValue(PKEY_AppUserModel_RelaunchCommand, v); PropVariantClear(&v); }
        if (SUCCEEDED(InitPropVariantFromString(L"Pixel Neon Smileys", &v))) { store->SetValue(PKEY_AppUserModel_RelaunchDisplayNameResource, v); PropVariantClear(&v); }
        if (SUCCEEDED(InitPropVariantFromString(icone.c_str(), &v))) { store->SetValue(PKEY_AppUserModel_RelaunchIconResource, v); PropVariantClear(&v); }
        store->Commit();
    }
    if (IsWindowVisible(g_hwnd)) {   // la barre des taches relit l'icone
        ComPtr<ITaskbarList> barre;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&barre))) && SUCCEEDED(barre->HrInit())) {
            barre->DeleteTab(g_hwnd);
            barre->AddTab(g_hwnd);
        }
    }
    if (g_tray.cbSize) {
        g_tray.hIcon = g_iconSmall;
        g_tray.uFlags = NIF_ICON;
        Shell_NotifyIconW(NIM_MODIFY, &g_tray);
    }
}

void SetTheme(int i) {
    g_theme = std::clamp(i, 0, int(std::size(THEMES)) - 1);
    const Theme& t = THEMES[g_theme];
    C_BG = t.bg; C_PANEL = t.panel; C_PANEL_HI = t.panelHi; C_PANEL_ACT = t.panelAct;
    C_CYAN = t.accent; C_CHECK = t.check; C_MCRN = t.warn; C_GREEN = t.ok;
    C_TEXT = t.text; C_DIM = t.dim; C_BORDER = t.border; C_BORDER_LT = t.borderLt;
    C_TITLE = t.title; C_SECTION = t.section;
    if (g_hwnd) {
        BOOL dark = t.light ? FALSE : TRUE;
        DwmSetWindowAttribute(g_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        const COLORREF caption = RGB((t.caption >> 16) & 0xFF, (t.caption >> 8) & 0xFF, t.caption & 0xFF);
        const COLORREF frame = RGB((t.frame >> 16) & 0xFF, (t.frame >> 8) & 0xFF, t.frame & 0xFF);
        const COLORREF text = RGB((t.text >> 16) & 0xFF, (t.text >> 8) & 0xFF, t.text & 0xFF);
        DwmSetWindowAttribute(g_hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
        DwmSetWindowAttribute(g_hwnd, DWMWA_BORDER_COLOR, &frame, sizeof(frame));
        DwmSetWindowAttribute(g_hwnd, DWMWA_TEXT_COLOR, &text, sizeof(text));
    }
    IconeDuTheme();
    if (ImGui::GetCurrentContext()) ApplyTheme(g_hwnd ? GetDpiForWindow(g_hwnd) / 96.0f : 1.0f);
}

int SavedTheme() {
    const std::string nom = Utf8(LireTexte(L"theme", L"EXPANSE"));
    for (int i = 0; i < int(std::size(THEMES)); ++i) if (nom == THEMES[i].name) return i;
    return 0;
}

ImFont* LoadFont(ImGuiIO& io) {
    if (HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA)) {
        if (HGLOBAL glob = LoadResource(nullptr, res)) {
            void* data = LockResource(glob);
            const DWORD size = SizeofResource(nullptr, res);
            if (data && size) {
                ImFontConfig cfg;
                cfg.FontDataOwnedByAtlas = false;
                if (ImFont* f = io.Fonts->AddFontFromMemoryTTF(data, int(size), 16.0f, &cfg)) {
                    // Ses kaomojis melangent japonais, thai, coreen, devanagari, yi, georgien : les polices
                    // de Windows prennent le relais quand Share Tech Mono n'a pas la lettre.
                    const char* secours[] = {"segoeui.ttf", "seguisym.ttf", "msgothic.ttc", "malgun.ttf", "LeelawUI.ttf",
                                             "Nirmala.ttf", "msyi.ttf", "sylfaen.ttf", "seguiemj.ttf"};
                    for (const char* s : secours) {
                        const std::string chemin = std::string("C:\\Windows\\Fonts\\") + s;
                        if (GetFileAttributesA(chemin.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                        ImFontConfig m;
                        m.MergeMode = true;
                        io.Fonts->AddFontFromFileTTF(chemin.c_str(), 16.0f, &m);
                    }
                    return f;
                }
            }
        }
    }
    return io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f);
}

void Led(ImU32 col) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float r = 4.0f * ImGui::GetStyle().FontScaleDpi;
    p.x += r + 1; p.y += ImGui::GetTextLineHeight() * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(p, r + 2.5f, (col & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 50));
    dl->AddCircleFilled(p, r, col);
    ImGui::Dummy(ImVec2(2 * r + 2, ImGui::GetTextLineHeight()));
}

// ---------- Les boutons a emoji ----------

float S() { return ImGui::GetStyle().FontScaleDpi; }
int TailleEmoji() { return std::max(16, int(std::lround(26.0f * S()))); }

// Un bouton avec un bord accentue quand il est choisi (×1 ×3 ×5, familles), comme sur la maquette
bool BoutonChoix(const char* label, bool choisi) {
    if (choisi) {
        ImGui::PushStyleColor(ImGuiCol_Border, Col(C_CYAN));
        ImGui::PushStyleColor(ImGuiCol_Text, Col(C_CYAN));
    }
    const bool clic = ImGui::Button(label);
    if (choisi) ImGui::PopStyleColor(2);
    return clic;
}

// Un emoji dans sa case. Clic : il part dans sa fenetre. Clic droit : preferes.
// Glisser pour trier : on attrape une case ou une ligne, on la lache a sa nouvelle place
struct Deplacement { int de = -1, vers = -1; };
void Glisser(const char* type, int index, Deplacement& d) {
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
        ImGui::SetDragDropPayload(type, &index, sizeof(index));
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(type)) { d.de = *static_cast<const int*>(p->Data); d.vers = index; }
        ImGui::EndDragDropTarget();
    }
}
template <class V> bool Deplacer(V& v, const Deplacement& d) {
    if (d.de < 0 || d.vers < 0 || d.de == d.vers || d.de >= int(v.size()) || d.vers >= int(v.size())) return false;
    auto x = v[size_t(d.de)];
    v.erase(v.begin() + d.de);
    v.insert(v.begin() + d.vers, x);
    return true;
}

bool CaseEmoji(int id, const std::string& e, ImVec2 taille, const char* nom, Deplacement* tri = nullptr) {
    ImGui::PushID(id);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool clic = ImGui::InvisibleButton("##e", taille);
    if (tri) Glisser("PREFERE", id, *tri);
    const bool survol = ImGui::IsItemHovered();
    const bool appui = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b(a.x + taille.x, a.y + taille.y);
    const float r = ImGui::GetStyle().FrameRounding;
    dl->AddRectFilled(a, b, U32(appui ? C_PANEL_ACT : survol ? C_PANEL_HI : C_PANEL), r);
    dl->AddRect(a, b, U32(survol ? C_CYAN : C_BORDER), r);
    const float t = float(TailleEmoji());
    DessinerImage(dl, e, ImVec2(std::floor(a.x + (taille.x - t) * 0.5f), std::floor(a.y + (taille.y - t) * 0.5f)), t);
    const bool prefere = std::find(g_preferes.begin(), g_preferes.end(), e) != g_preferes.end();
    if (ImGui::BeginPopupContextItem("##menu")) {
        if (ImGui::MenuItem(prefere ? T("Retirer des préférés", "Remove from favorites") : T("Ajouter aux préférés", "Add to favorites"))) {
            auto it = std::find(g_preferes.begin(), g_preferes.end(), e);
            if (it != g_preferes.end()) g_preferes.erase(it);
            else g_preferes.push_back(e);
            SauverPreferes();
        }
        if (ImGui::MenuItem(T("Créer un raccourci", "Create a shortcut"))) {
            strncpy_s(g_rTexte, e.c_str(), _TRUNCATE);
            strncpy_s(g_rAbbr, "/", _TRUNCATE);
            g_reglages = true;
            g_focusAbbr = true;
            SetForegroundWindow(g_hwnd);   // le clavier pour taper le raccourci
        }
        ImGui::EndPopup();
    } else if (survol && nom && *nom) {
        auto r = g_abbrParEmoji.find(e);
        const char* aide = T("clic droit : préférés, raccourci", "right-click: favorites, shortcut");
        if (r != g_abbrParEmoji.end()) ImGui::SetTooltip("%s\n%s\n%s", nom, r->second.c_str(), aide);
        else ImGui::SetTooltip("%s\n%s", nom, aide);
    }
    ImGui::PopID();
    return clic;
}

// Une grille de 8 colonnes qui prend toute la largeur
void Grille(const char* id, std::span<const int> indices, const std::vector<std::string>* libres, int lignesVisibles) {
    const int colonnes = 8;
    const float gap = 6.0f * S();
    const int n = libres ? int(libres->size()) : int(indices.size());
    const float largeur = ImGui::GetContentRegionAvail().x;
    const float w = std::floor((largeur - gap * (colonnes - 1) - (lignesVisibles ? ImGui::GetStyle().ScrollbarSize + gap : 0)) / colonnes);
    const float h = std::floor(w * 0.74f);
    const int lignes = (n + colonnes - 1) / colonnes;
    bool defile = lignesVisibles > 0 && lignes > lignesVisibles;
    if (defile) ImGui::BeginChild(id, ImVec2(0, lignesVisibles * (h + gap) - gap), ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (int k = 0; k < n; ++k) {
        if (k % colonnes) ImGui::SameLine();
        const std::string e = libres ? (*libres)[size_t(k)] : AvecPeau(EMOJIS[indices[size_t(k)]].emoji);
        const std::string base = libres ? e : std::string(EMOJIS[indices[size_t(k)]].emoji);
        auto it = g_parEmoji.find(base);
        const char* nom = it != g_parEmoji.end() ? NomEmoji(it->second) : nullptr;
        if (CaseEmoji(k, e, ImVec2(w, h), nom)) Envoyer(base);
    }
    ImGui::PopStyleVar();
    if (defile) ImGui::EndChild();
}

void BulleMixte(const std::string& texte);   // plus bas, avec la page des raccourcis
std::string g_bulleEssai;                    // --bulle=<texte> : la bulle montree dans une capture

// ---------- Les blocs de la fenetre ----------

void Entete() {
    const float top = ImGui::GetCursorPosY();
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(g_font, 24.0f);
    ImGui::TextColored(Col(C_TEXT), "PIXEL NEON ");
    ImGui::SameLine(0, 0);
    ImGui::TextColored(Col(C_TITLE), "SMILEYS");
    ImGui::PopFont();
    const char* version = "v" PNS_VERSION;
    // Sur la page principale : MORSE et RÉGLAGES ; ailleurs : RETOUR
    const bool ailleurs = g_reglages || g_morsePage;
    const char* label = ailleurs ? T("RETOUR", "BACK") : T("RÉGLAGES", "SETTINGS");
    const float wVer = ImGui::CalcTextSize(version).x;
    float wBtn = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
    if (!ailleurs) wBtn += ImGui::CalcTextSize("CODES").x + ImGui::GetStyle().FramePadding.x * 2 + 8.0f;
    const float led = 14.0f * S();
    ImGui::SameLine();
    ImGui::SetCursorPos(ImVec2(right - wVer - led - wBtn - 16.0f, top + 4.0f));
    if (!ailleurs) {
        if (ImGui::SmallButton("CODES")) g_morsePage = true;
        ImGui::SameLine(0, 8.0f);
        ImGui::SetCursorPosY(top + 4.0f);   // les deux boutons sur la meme ligne
        if (ImGui::SmallButton(label)) g_reglages = true;
    } else if (ImGui::SmallButton(label)) {
        g_reglages = false;
        g_morsePage = false;
    }
    ImGui::SameLine(0, 12.0f);
    ImGui::SetCursorPosY(top + 4.0f);
    // La LED : verte quand une fenetre attend ses emojis
    Led(g_cible && IsWindow(g_cible) ? U32(C_GREEN) : U32(C_DIM));
    if (ImGui::IsItemHovered()) {
        wchar_t titre[128] = L"";
        if (g_cible) GetWindowTextW(g_cible, titre, 128);
        ImGui::SetTooltip(T("Les emojis vont dans : %s", "Emojis go to: %s"),
                          g_cible ? Utf8(titre).c_str() : T("aucune fenetre", "no window"));
    }
    ImGui::SameLine(0, 6.0f);
    ImGui::SetCursorPosY(top + 4.0f);
    ImGui::TextDisabled("%s", version);
    ImGui::Separator();
}

void LigneDernier() {
    ImGui::TextDisabled("%s", T("DERNIER", "LAST"));
    ImGui::SameLine();
    if (g_dernier.empty()) {
        ImGui::TextColored(Col(C_MCRN), "%s", T("Clique un emoji", "Click an emoji"));
        return;
    }
    const float t = ImGui::GetTextLineHeight() * 1.15f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    DessinerImage(ImGui::GetWindowDrawList(), g_dernier, ImVec2(p.x, p.y - (t - ImGui::GetTextLineHeight()) * 0.5f), t);
    ImGui::Dummy(ImVec2(t, ImGui::GetTextLineHeight()));
    ImGui::SameLine();
    ImGui::TextColored(Col(C_MCRN), "%s", g_dernierNom.c_str());
}

void BlocRecherche() {
    ImGui::BeginChild("##recherche", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("RECHERCHE", "SEARCH"));
    const char* fois[] = {"×1", "×3", "×5", "×10"};   // ×10
    const int valeurs[] = {1, 3, 5, 10};
    float w = 0;
    for (const char* f : fois) w += ImGui::CalcTextSize(f).x + ImGui::GetStyle().FramePadding.x * 2;
    w += ImGui::GetStyle().ItemSpacing.x * 3;
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w);
    const float yFois = ImGui::GetCursorPosY() - ImGui::GetStyle().FramePadding.y;
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        ImGui::SetCursorPosY(yFois);   // ×1 ×3 ×5 a la meme hauteur
        if (BoutonChoix(fois[i], g_fois == valeurs[i])) { g_fois = valeurs[i]; EcrireNombre(L"fois", g_fois); }
    }
    ImGui::SetNextItemWidth(-1);
    bool entree = ImGui::InputTextWithHint("##q", T("coeur, chat, caf\xC3\xA9", "heart, cat, coffee"), g_recherche, sizeof(g_recherche),
                                                 ImGuiInputTextFlags_EnterReturnsTrue);
    // La fenetre ne prend jamais la main au clic : seule la
    // recherche la prend, pour recevoir le clavier.
    // A CHAQUE clic : le champ reste « actif » quand elle part ailleurs, il ne se reactivait donc pas
    if (ImGui::IsItemActivated() || ImGui::IsItemClicked()) PrendreClavier();
    if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) g_recherche[0] = 0;
    // Entree dans la recherche : le raccourci exact d'abord (« /feu »), sinon le premier emoji trouve
    if (entree && g_recherche[0] == '/' ) {
        const std::wstring cle = Minuscules(Wide(g_recherche));
        for (const auto& r : g_raccourcis) {
            if (Minuscules(Wide(r.abbr)) == cle) { Taper(r.texte); g_recherche[0] = 0; entree = false; break; }
        }
    }
    if (entree && g_recherche[0]) {   // Entree : le premier trouve part
        const std::vector<int> r = Chercher(g_recherche);
        if (!r.empty()) Envoyer(EMOJIS[r.front()].emoji);
    }
    ImGui::EndChild();
}

void BlocPreferes() {
    ImGui::BeginChild("##preferes", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("PR\xC3\x89" "F\xC3\x89R\xC3\x89S", "FAVORITES"));
    std::vector<std::string> montres;
    for (const auto& p : g_preferes) montres.push_back(AvecPeau(p));
    if (montres.empty()) ImGui::TextDisabled("%s", T("Clic droit sur un emoji pour l'ajouter ici", "Right-click an emoji to add it here"));
    // Les preferes gardent leur emoji de base pour l'envoi (la peau s'ajoute a l'envoi)
    const int colonnes = 8;
    const float gap = 6.0f * S();
    const float w = std::floor((ImGui::GetContentRegionAvail().x - gap * (colonnes - 1)) / colonnes);
    const float h = std::floor(w * 0.74f);
    Deplacement tri;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (size_t k = 0; k < g_preferes.size(); ++k) {
        if (k % colonnes) ImGui::SameLine();
        const std::string base = g_preferes[k];
        auto it = g_parEmoji.find(base);
        if (CaseEmoji(int(k), montres[k], ImVec2(w, h), it != g_parEmoji.end() ? NomEmoji(it->second) : nullptr, &tri)) Envoyer(base);
        if (k >= g_preferes.size()) break;   // un clic droit vient de le retirer
    }
    ImGui::PopStyleVar();
    if (Deplacer(g_preferes, tri)) SauverPreferes();
    ImGui::EndChild();
}

void BlocCombos() {
    ImGui::BeginChild("##combos", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "COMBOS");
    const float t = std::floor(18.0f * S());
    const ImGuiStyle& st = ImGui::GetStyle();
    const float droite = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    float x = 0;
    if (g_combos.empty()) ImGui::TextDisabled("%s", T("Aucun combo : RÉGLAGES pour en créer un.", "No combo yet: create one in SETTINGS."));
    int retirer = -1;
    Deplacement tri;
    for (int i = 0; i < int(g_combos.size()); ++i) {
        const ComboV& c = g_combos[size_t(i)];
        const float wTexte = ImGui::CalcTextSize(c.nom.c_str()).x;
        const float w = st.FramePadding.x * 2 + c.montre.size() * (t + 3.0f * S()) + 6.0f * S() + wTexte;
        const float h = std::max(t, ImGui::GetTextLineHeight()) + st.FramePadding.y * 2 + 4.0f * S();
        if (i && x + st.ItemSpacing.x + w <= droite) ImGui::SameLine();
        ImGui::PushID(i);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##c", ImVec2(w, h))) {
            Taper(c.texte);
            if (!c.montre.empty()) g_dernier = c.montre.front();
            g_dernierNom = c.nom;
        }
        Glisser("COMBO", i, tri);
        // Clic droit : le modifier ou le retirer
        if (ImGui::BeginPopupContextItem("##menu")) {
            if (ImGui::MenuItem(T("Modifier ce combo", "Edit this combo"))) {
                g_cEdition = i;
                strncpy_s(g_cNom, c.nom.c_str(), _TRUNCATE);
                strncpy_s(g_cTexte, c.texte.c_str(), _TRUNCATE);
                g_reglages = true;
            }
            if (ImGui::MenuItem(T("Retirer ce combo", "Remove this combo"))) retirer = i;
            ImGui::EndPopup();
        }
        const bool survol = ImGui::IsItemHovered();
        x = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), U32(ImGui::IsItemActive() ? C_PANEL_ACT : survol ? C_PANEL_HI : C_PANEL), st.FrameRounding);
        dl->AddRect(a, ImVec2(a.x + w, a.y + h), U32(survol ? C_CYAN : C_BORDER), st.FrameRounding);
        float px = a.x + st.FramePadding.x;
        for (const std::string& e : c.montre) {
            DessinerImage(dl, e, ImVec2(px, std::floor(a.y + (h - t) * 0.5f)), t);
            px += t + 3.0f * S();
        }
        dl->AddText(ImVec2(px + 3.0f * S(), a.y + (h - ImGui::GetTextLineHeight()) * 0.5f), U32(C_TEXT), c.nom.c_str());
        if (survol && !ImGui::IsPopupOpen("##menu")) BulleMixte(c.texte);
        ImGui::PopID();
    }
    if (Deplacer(g_combos, tri)) { SauverCombos(); g_cEdition = -1; g_cNom[0] = 0; g_cTexte[0] = 0; }
    if (retirer >= 0) RetirerCombo(retirer);
    ImGui::EndChild();
}

void BlocFamilles() {
    ImGui::BeginChild("##familles", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    if (g_recherche[0]) {
        const std::vector<int> r = Chercher(g_recherche);
        ImGui::TextColored(Col(C_SECTION), "%s  \xC2\xB7  %d", T("R\xC3\x89SULTATS", "RESULTS"), int(r.size()));
        if (r.empty()) ImGui::TextDisabled(T("Rien pour \xC2\xAB %s \xC2\xBB", "Nothing for \"%s\""), g_recherche);
        else Grille("##resultats", r, nullptr, 5);
        ImGui::EndChild();
        return;
    }
    ImGui::TextColored(Col(C_SECTION), "%s", T("FAMILLES", "CATEGORIES"));
    const float droite = ImGui::GetContentRegionAvail().x;
    float x = 0;
    const char* const* noms = g_en ? FAMILLES_EN : FAMILLES;
    for (int i = 0; i < int(std::size(FAMILLES)); ++i) {
        const float w = ImGui::CalcTextSize(noms[i]).x + ImGui::GetStyle().FramePadding.x * 2;
        if (i && x + ImGui::GetStyle().ItemSpacing.x + w <= droite) { ImGui::SameLine(); x += ImGui::GetStyle().ItemSpacing.x; }
        else x = 0;
        x += w;
        if (BoutonChoix(noms[i], g_famille == i)) { g_famille = i; EcrireNombre(L"famille", i); }
    }
    ImGui::Dummy(ImVec2(0, 2.0f * S()));
    Grille("##grille", FAMILLES_INDEX[g_famille], nullptr, 5);
    ImGui::EndChild();
}

void SetAutostart(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring v = L"\"" + std::wstring(exe) + L"\" --tray";
        RegSetValueExW(k, RUN_NAME, 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()), DWORD((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, RUN_NAME);
    }
    RegCloseKey(k);
    g_autostart = on;
}
bool AutostartOn() {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
    const bool on = RegQueryValueExW(k, RUN_NAME, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(k);
    return on;
}

void Pied() {
    bool autostart = g_autostart;
    if (ImGui::Checkbox(T("D\xC3\x89MARRER AVEC WINDOWS", "START WITH WINDOWS"), &autostart)) SetAutostart(autostart);
    ImGui::SameLine(0, 18.0f);
    if (ImGui::Checkbox(T("AU-DESSUS", "ON TOP"), &g_topmost)) {
        SetWindowPos(g_hwnd, g_topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        EcrireNombre(L"topmost", g_topmost ? 1 : 0);
    }
    const float wCombo = 120.0f * S();
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - wCombo);
    ImGui::SetNextItemWidth(wCombo);
    if (ImGui::BeginCombo("##theme", THEMES[g_theme].name, ImGuiComboFlags_HeightLargest)) {
        for (int i = 0; i < int(std::size(THEMES)); ++i) {
            if (ImGui::Selectable(THEMES[i].name, i == g_theme) && i != g_theme) {
                g_pendingTheme = i;
                EcrireTexte(L"theme", Wide(THEMES[i].name));
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Th\xC3\xA8me", "Theme"));
}

// Un texte avec ses emojis en couleurs, sur une ligne, coupe au bord
void TexteMixte(ImDrawList* dl, ImVec2 p, const std::vector<Segment>& segs, float limite, unsigned couleur) {
    const float h = ImGui::GetTextLineHeight();
    const float t = std::floor(h * 1.1f);
    for (const Segment& s : segs) {
        if (p.x >= limite) break;
        if (s.emoji) {
            DessinerImage(dl, s.s, ImVec2(p.x, p.y + (h - t) * 0.5f), t);
            p.x += t + 2.0f * S();
        } else {
            dl->AddText(p, U32(couleur), s.s.c_str());
            p.x += ImGui::CalcTextSize(s.s.c_str()).x;
        }
    }
}

// Une bulle qui montre un texte avec ses emojis en couleurs, a la ligne si c'est long
// (la police seule les montrait en « � »)
void BulleMixte(const std::string& texte) {
    const std::vector<Segment> segs = Decouper(texte);
    const float h = ImGui::GetTextLineHeight();
    const float t = std::floor(h * 1.15f);
    const float largeurMax = 380.0f * S();
    ImGui::BeginTooltip();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float x = 0, y = 0, largeur = 0;
    auto retour = [&] { largeur = std::max(largeur, x); x = 0; y += std::max(h, t) + 2.0f * S(); };
    for (const Segment& s : segs) {
        if (s.emoji) {
            if (x + t > largeurMax && x > 0) retour();
            DessinerImage(dl, s.s, ImVec2(o.x + x, o.y + y + (h - t) * 0.5f), t);
            x += t + 2.0f * S();
            continue;
        }
        // Le texte, mot par mot (les espaces restent avec le mot qui les precede)
        size_t i = 0;
        while (i < s.s.size()) {
            size_t j = s.s.find(' ', i);
            j = j == std::string::npos ? s.s.size() : j + 1;
            const std::string mot = s.s.substr(i, j - i);
            const float w = ImGui::CalcTextSize(mot.c_str()).x;
            if (x + w > largeurMax && x > 0) retour();
            dl->AddText(ImVec2(o.x + x, o.y + y), U32(C_TEXT), mot.c_str());
            x += w;
            i = j;
        }
    }
    largeur = std::max(largeur, x);
    ImGui::Dummy(ImVec2(largeur, y + std::max(h, t)));
    ImGui::EndTooltip();
}

int RaccourciDansChamp(ImGuiInputTextCallbackData* d) {
    const int fin = d->CursorPos;
    if (fin < 2 || d->Buf[fin - 1] != ' ') return 0;
    const std::string avant(d->Buf, size_t(fin - 1));
    const std::string* abbr = nullptr;
    const std::string* texte = nullptr;
    auto essayer = [&](const std::string& a, const std::string& t) {
        const size_t n = a.size();
        if (n > avant.size() || (abbr && n <= abbr->size())) return;
        if (Minuscules(Wide(avant.substr(avant.size() - n))) != Minuscules(Wide(a))) return;
        if (n < avant.size() && avant[avant.size() - n - 1] != ' ') return;
        abbr = &a;
        texte = &t;
    };
    for (const auto& r : g_raccourcis) essayer(r.abbr, r.texte);
    // Les combos aussi (« /nom »), apres ses raccourcis : a longueur egale, le raccourci garde la place
    for (const auto& [a, t] : g_combosClavier) essayer(a, t);
    if (!abbr) return 0;
    const int debut = fin - 1 - int(abbr->size());
    const std::string mis = *texte + " ";
    d->DeleteChars(debut, fin - debut);
    d->InsertChars(debut, mis.c_str());
    return 0;
}

// Un champ texte : il prend la main au clic, pour recevoir le clavier (la fenetre ne la prend pas seule)
bool Champ(const char* id, const char* aide, char* buf, size_t taille, float largeur, ImGuiInputTextFlags flags = 0) {
    ImGui::SetNextItemWidth(largeur);
    // Dans les champs « texte », les raccourcis se remplacent aussi (/feu puis espace), directement dans le champ
    const bool texte = !strcmp(id, "##texte") || !strcmp(id, "##ctexte") || !strcmp(id, "##phrase");
    const bool r = ImGui::InputTextWithHint(id, aide, buf, taille, texte ? flags | ImGuiInputTextFlags_CallbackEdit : flags,
                                            texte ? RaccourciDansChamp : nullptr);
    if (ImGui::IsItemActivated() || ImGui::IsItemClicked()) PrendreClavier();
    // Clic droit : coller, copier, effacer
    if (ImGui::BeginPopupContextItem("##menuChamp")) {
        if (ImGui::MenuItem(T("Coller", "Paste"))) {
            if (const char* c = ImGui::GetClipboardText()) {
                ImGui::ClearActiveID();   // sinon le champ actif garde son ancien texte
                strncat_s(buf, taille, c, _TRUNCATE);
            }
        }
        if (ImGui::MenuItem(T("Copier", "Copy"), nullptr, false, buf[0] != 0)) ImGui::SetClipboardText(buf);
        if (ImGui::MenuItem(T("Effacer", "Clear"), nullptr, false, buf[0] != 0)) { ImGui::ClearActiveID(); buf[0] = 0; }
        ImGui::EndPopup();
    }
    return r;
}

// Ses preferes sous un champ texte : un clic ajoute l'emoji au bout
void PreferesPourChamp(const char* id, char* buf, size_t taille) {
    ImGui::PushID(id);
    const float t = std::floor(18.0f * S());
    const float c = t + 8.0f * S(), gap = 3.0f * S();
    const float droite = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    for (size_t k = 0; k < g_preferes.size(); ++k) {
        if (k && ImGui::GetItemRectMax().x + gap + c <= droite) ImGui::SameLine(0, gap);
        ImGui::PushID(int(k));
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const std::string e = AvecPeau(g_preferes[k]);
        if (ImGui::InvisibleButton("##f", ImVec2(c, c))) {
            ImGui::ClearActiveID();
            if (strlen(buf) + e.size() < taille) strcat_s(buf, taille, e.c_str());
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (ImGui::IsItemHovered()) dl->AddRectFilled(a, ImVec2(a.x + c, a.y + c), U32(C_PANEL_HI), ImGui::GetStyle().FrameRounding);
        DessinerImage(dl, e, ImVec2(a.x + 4.0f * S(), a.y + 4.0f * S()), t);
        ImGui::PopID();
    }
    ImGui::PopID();
}

int g_essaiChamp = 0;
std::wstring g_essaiJournal;

void BlocRaccourcis() {
    ImGui::BeginChild("##raccourcis", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s  ·  %d", T("RACCOURCIS", "SHORTCUTS"), int(g_raccourcis.size()));
    bool actifs = g_rActifs;
    const float wCase = ImGui::CalcTextSize(T("ACTIFS", "ENABLED")).x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - wCase);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().FramePadding.y);
    if (ImGui::Checkbox(T("ACTIFS", "ENABLED"), &actifs)) { g_rActifs = actifs; EcrireNombre(L"raccourcis_actifs", actifs ? 1 : 0); }
    if (!g_rActifs) ImGui::TextDisabled("%s", T("En pause.", "Paused."));
    else if (g_ahkTourne) ImGui::TextColored(Col(C_MCRN), "%s", T("Ton script Smileys tourne : les miens attendent qu'il s'arrête.",
                                                                  "Your Smileys script is running: these wait until it stops."));
    else ImGui::TextColored(Col(C_GREEN), "%s", T("Ils marchent partout.", "They work everywhere."));

    // Ajouter, ou modifier celui qu'on a clique dans la liste (son nom et son texte)
    if (g_rEdition >= int(g_raccourcis.size())) g_rEdition = -1;
    const bool edition = g_rEdition >= 0;
    const ImGuiStyle& st = ImGui::GetStyle();
    const char* action = edition ? T("MODIFIER", "SAVE") : T("AJOUTER", "ADD");
    const float gap = st.ItemSpacing.x;
    const float wBtn = ImGui::CalcTextSize(action).x + st.FramePadding.x * 2 +
                       (edition ? ImGui::CalcTextSize(T("ANNULER", "CANCEL")).x + st.FramePadding.x * 2 + gap : 0.0f);
    const float wAbbr = 110.0f * S();
    if (g_focusAbbr) { ImGui::SetKeyboardFocusHere(); g_focusAbbr = false; }
    bool valider = Champ("##abbr", "/pizza", g_rAbbr, sizeof(g_rAbbr), wAbbr, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (g_essaiChamp > 0) { --g_essaiChamp; ImGui::SetKeyboardFocusHere(); }
    valider |= Champ("##texte", T("texte ou emojis", "text or emojis"), g_rTexte, sizeof(g_rTexte), ImGui::GetContentRegionAvail().x - wBtn - gap,
                     ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (BoutonChoix(action, edition) || valider) {
        std::string a = g_rAbbr;
        a.erase(std::remove(a.begin(), a.end(), ' '), a.end());
        if (!a.empty() && g_rTexte[0]) {
            if (edition) ModifierRaccourci(size_t(g_rEdition), a, g_rTexte);
            else AjouterRaccourci(a, g_rTexte);
            g_rAbbr[0] = 0;
            g_rTexte[0] = 0;
            g_rEdition = -1;
        }
    }
    if (edition) {
        ImGui::SameLine();
        if (ImGui::Button(T("ANNULER", "CANCEL"))) { g_rAbbr[0] = 0; g_rTexte[0] = 0; g_rEdition = -1; }
    }
    PreferesPourChamp("rac", g_rTexte, sizeof(g_rTexte));
    if (g_rEdition >= 0) ImGui::TextColored(Col(C_CYAN), T("Tu modifies %s : change son nom, son texte, puis MODIFIER.",
                                                           "Editing %s: change its name or text, then SAVE."),
                                            g_raccourcis[size_t(g_rEdition)].abbr.c_str());
    else ImGui::TextDisabled("%s", T("Clique un raccourci pour le modifier.", "Click a shortcut to edit it."));

    // Chercher dans la liste : par son nom, son texte, ou le nom de son emoji (« fondre », « feu »)
    Champ("##filtre", T("chercher un raccourci : fondre, coeur, /lol", "find a shortcut: melting, heart, /lol"), g_rFiltre, sizeof(g_rFiltre), -1);
    std::vector<int> visibles;
    if (g_rFiltre[0]) {
        const std::string f = Plier(g_rFiltre);
        std::unordered_map<std::string, int> emojis;
        for (int i : Chercher(g_rFiltre)) emojis[EMOJIS[i].emoji] = 1;
        for (int i = 0; i < int(g_raccourcis.size()); ++i) {
            const Raccourci& r = g_raccourcis[size_t(i)];
            if (Plier(r.abbr).find(f) != std::string::npos || Plier(r.texte).find(f) != std::string::npos ||
                (!r.segs.empty() && r.segs[0].emoji && emojis.count(r.segs[0].s)))
                visibles.push_back(i);
        }
    } else {
        for (int i = 0; i < int(g_raccourcis.size()); ++i) visibles.push_back(i);
    }

    // La liste : un clic la met dans les champs pour la modifier, × la retire
    const float ligne = ImGui::GetFrameHeight();
    ImGui::BeginChild("##liste", ImVec2(0, (ligne + 2.0f * S()) * 8), ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 2.0f * S()));
    ImGuiListClipper clip;
    clip.Begin(int(visibles.size()), ligne);
    int retirer = -1;
    Deplacement tri;
    while (clip.Step()) {
        for (int v = clip.DisplayStart; v < clip.DisplayEnd; ++v) {
            const int i = visibles[size_t(v)];
            const Raccourci& r = g_raccourcis[size_t(i)];
            ImGui::PushID(i);
            const ImVec2 a = ImGui::GetCursorScreenPos();
            const float largeur = ImGui::GetContentRegionAvail().x;
            const float wX = ImGui::GetFrameHeight();
            if (ImGui::Selectable("##r", i == g_rEdition, ImGuiSelectableFlags_AllowOverlap, ImVec2(largeur - wX - gap, ligne))) {
                strncpy_s(g_rAbbr, r.abbr.c_str(), _TRUNCATE);
                strncpy_s(g_rTexte, r.texte.c_str(), _TRUNCATE);
                g_rEdition = i;
            }
            Glisser("RACCOURCI", i, tri);
            if (ImGui::IsItemHovered()) BulleMixte(r.texte);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float y = a.y + (ligne - ImGui::GetTextLineHeight()) * 0.5f;
            dl->AddText(ImVec2(a.x + 4.0f * S(), y), U32(C_CYAN), r.abbr.c_str());
            TexteMixte(dl, ImVec2(a.x + 130.0f * S(), y), r.segs, a.x + largeur - wX - gap * 2, C_TEXT);
            ImGui::SameLine(largeur - wX + ImGui::GetStyle().WindowPadding.x * 0);
            if (ImGui::Button("×", ImVec2(wX, ligne))) retirer = i;
            ImGui::PopID();
        }
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
    if (Deplacer(g_raccourcis, tri)) {
        SauverRaccourcis();
        PublierTable();
        g_rEdition = -1; g_rAbbr[0] = 0; g_rTexte[0] = 0;
    }
    if (retirer >= 0) {
        RetirerRaccourci(size_t(retirer));
        if (g_rEdition == retirer) { g_rEdition = -1; g_rAbbr[0] = 0; g_rTexte[0] = 0; }
        else if (g_rEdition > retirer) --g_rEdition;
    }
    ImGui::EndChild();
}

// Les combos dans RÉGLAGES : un nom, un texte (emojis et mots), ajouter, modifier, retirer
void BlocCombosReglages() {
    ImGui::BeginChild("##combosReglages", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "COMBOS  ·  %d", int(g_combos.size()));
    if (g_cEdition >= int(g_combos.size())) g_cEdition = -1;
    const bool edition = g_cEdition >= 0;
    const ImGuiStyle& st = ImGui::GetStyle();
    const float gap = st.ItemSpacing.x;
    const char* action = edition ? T("MODIFIER", "SAVE") : T("AJOUTER", "ADD");
    const float wBtn = ImGui::CalcTextSize(action).x + st.FramePadding.x * 2 +
                       (edition ? ImGui::CalcTextSize(T("ANNULER", "CANCEL")).x + st.FramePadding.x * 2 + gap : 0.0f);
    bool valider = Champ("##cnom", T("nom", "name"), g_cNom, sizeof(g_cNom), 110.0f * S(), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    valider |= Champ("##ctexte", T("texte ou emojis", "text or emojis"), g_cTexte, sizeof(g_cTexte), ImGui::GetContentRegionAvail().x - wBtn - gap,
                     ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (BoutonChoix(action, edition) || valider) {
        if (g_cNom[0] && g_cTexte[0]) {
            EnregistrerCombo(g_cEdition, g_cNom, g_cTexte);
            g_cNom[0] = 0; g_cTexte[0] = 0; g_cEdition = -1;
        }
    }
    if (edition) {
        ImGui::SameLine();
        if (ImGui::Button(T("ANNULER##c", "CANCEL##c"))) { g_cNom[0] = 0; g_cTexte[0] = 0; g_cEdition = -1; }
        PreferesPourChamp("combo", g_cTexte, sizeof(g_cTexte));
        if (g_cEdition >= 0) ImGui::TextColored(Col(C_CYAN), T("Tu modifies %s : change son nom, son texte, puis MODIFIER.",
                                                               "Editing %s: change its name or text, then SAVE."),
                                                g_combos[size_t(g_cEdition)].nom.c_str());
    } else {
        PreferesPourChamp("combo", g_cTexte, sizeof(g_cTexte));
        ImGui::TextDisabled("%s", T("Clique un combo pour le modifier.", "Click a combo to edit it."));
        ImGui::TextDisabled("%s", T("Au clavier : /nom puis espace.", "From the keyboard: /name then space."));
    }
    const float ligne = ImGui::GetFrameHeight();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 2.0f * S()));
    int retirer = -1;
    Deplacement tri;
    for (int i = 0; i < int(g_combos.size()); ++i) {
        const ComboV& c = g_combos[size_t(i)];
        ImGui::PushID(i);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const float largeur = ImGui::GetContentRegionAvail().x;
        const float wX = ImGui::GetFrameHeight();
        if (ImGui::Selectable("##c", i == g_cEdition, ImGuiSelectableFlags_AllowOverlap, ImVec2(largeur - wX - gap, ligne))) {
            g_cEdition = i;
            strncpy_s(g_cNom, c.nom.c_str(), _TRUNCATE);
            strncpy_s(g_cTexte, c.texte.c_str(), _TRUNCATE);
        }
        Glisser("COMBO", i, tri);
        if (ImGui::IsItemHovered()) BulleMixte(c.texte);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float y = a.y + (ligne - ImGui::GetTextLineHeight()) * 0.5f;
        dl->AddText(ImVec2(a.x + 4.0f * S(), y), U32(C_CYAN), c.nom.c_str());
        TexteMixte(dl, ImVec2(a.x + 130.0f * S(), y), Decouper(c.texte), a.x + largeur - wX - gap * 2, C_TEXT);
        ImGui::SameLine(largeur - wX);
        if (ImGui::Button("×", ImVec2(wX, ligne))) retirer = i;
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    if (Deplacer(g_combos, tri)) { SauverCombos(); g_cEdition = -1; g_cNom[0] = 0; g_cTexte[0] = 0; }
    if (retirer >= 0) {
        RetirerCombo(retirer);
        if (g_cEdition == retirer) { g_cEdition = -1; g_cNom[0] = 0; g_cTexte[0] = 0; }
        else if (g_cEdition > retirer) --g_cEdition;
    }
    ImGui::EndChild();
}

// Auto suit la langue de Windows
void AppliquerLangue() {
    g_en = g_langue == 2 || (g_langue == 0 && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_FRENCH);
}

void ChoisirLangue(int langue) {
    g_langue = langue;
    EcrireNombre(L"langue", langue);
    AppliquerLangue();
    PreparerIndex();
    g_dernierNom = NomDe(g_dernier);
}

void PageReglages() {
    BlocRaccourcis();
    BlocCombosReglages();
    ImGui::BeginChild("##langue", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "LANGUE  ·  LANGUAGE");
    const char* langues[] = {"AUTO", "FRANÇAIS", "ENGLISH"};
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        if (BoutonChoix(langues[i], g_langue == i) && g_langue != i) ChoisirLangue(i);
    }
    ImGui::EndChild();

    ImGui::BeginChild("##taille", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("TAILLE DE LA FEN\xC3\x8ATRE", "WINDOW SIZE"));
    const int tailles[] = {100, 125, 150};
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        char l[16];
        std::snprintf(l, sizeof(l), T("%d %%", "%d%%"), tailles[i]);
        if (BoutonChoix(l, int(std::lround(g_uiScale * 100)) == tailles[i])) {
            g_uiScale = tailles[i] / 100.0f;
            EcrireNombre(L"ui_scale", tailles[i]);
            g_pendingResize = true;
        }
    }
    ImGui::EndChild();

    ImGui::BeginChild("##peau", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("COULEUR DE PEAU", "SKIN TONE"));
    std::vector<std::string> mains = {"✋"};
    auto it = g_parEmoji.find("✋");
    for (int i = 0; i < 5 && it != g_parEmoji.end(); ++i) mains.push_back(EMOJIS[it->second].peaux[i]);
    const float t = float(TailleEmoji());
    const ImGuiStyle& st = ImGui::GetStyle();
    for (int i = 0; i < int(mains.size()); ++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 taille(t + st.FramePadding.x * 2, t + st.FramePadding.y * 2);
        if (ImGui::InvisibleButton("##p", taille)) { g_peau = i; EcrireNombre(L"peau", i); Prechauffer(); }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, ImVec2(a.x + taille.x, a.y + taille.y), U32(ImGui::IsItemHovered() ? C_PANEL_HI : C_PANEL), st.FrameRounding);
        dl->AddRect(a, ImVec2(a.x + taille.x, a.y + taille.y), U32(g_peau == i ? C_CYAN : C_BORDER), st.FrameRounding);
        DessinerImage(dl, mains[size_t(i)], ImVec2(a.x + st.FramePadding.x, a.y + st.FramePadding.y), t);
        ImGui::PopID();
    }
    ImGui::TextDisabled("%s", T("Pour les emojis qui ont une peau : mains, personnes, gestes.",
                                "For emojis with a skin tone: hands, people, gestures."));
    ImGui::EndChild();

    ImGui::BeginChild("##aide", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("MODE D'EMPLOI", "HOW TO USE"));
    ImGui::TextWrapped("%s", T("Clic : l'emoji part dans la fen\xC3\xAAtre o\xC3\xB9 tu \xC3\xA9" "crivais.",
                               "Click: the emoji goes to the window you were typing in."));
    ImGui::TextWrapped("%s", T("Clic droit : tes préférés, ou un raccourci pour lui.", "Right-click: favorites, or a shortcut for it."));
    ImGui::TextWrapped("%s", T("Glisser : ranger préférés, combos et raccourcis.", "Drag: reorder favorites, combos and shortcuts."));
    ImGui::TextWrapped("%s", T("Entrée dans la recherche : le premier trouvé part (« /feu » aussi).",
                               "Enter in search: sends the first result (or a shortcut)."));
    ImGui::TextWrapped("%s", T("Les raccourcis marchent partout : /feu puis espace.", "Shortcuts work everywhere: /fire then space."));
    ImGui::TextWrapped("%s", T("Un nombre après un raccourci le répète : /feu10, /hot7.", "A number repeats a shortcut: /fire10."));
    ImGui::TextDisabled(T("%d emojis, noms et mots-cl\xC3\xA9s du CLDR en fran\xC3\xA7" "ais.", "%d emojis, English names and keywords from CLDR."), NB_EMOJIS);
    ImGui::EndChild();
}

// ---------- Morse et binaire ----------
// Morse : les lettres separees par une espace, les mots par « / », l'apostrophe coupe le mot
// (« JE t'aime » = .--- . / - / .- .. -- .).
// Binaire : chaque octet UTF-8 sur 8 chiffres, separes par une espace.

struct CodeMorse { char c; const char* code; };
const CodeMorse MORSE[] = {
    {'A', ".-"}, {'B', "-..."}, {'C', "-.-."}, {'D', "-.."}, {'E', "."}, {'F', "..-."}, {'G', "--."}, {'H', "...."},
    {'I', ".."}, {'J', ".---"}, {'K', "-.-"}, {'L', ".-.."}, {'M', "--"}, {'N', "-."}, {'O', "---"}, {'P', ".--."},
    {'Q', "--.-"}, {'R', ".-."}, {'S', "..."}, {'T', "-"}, {'U', "..-"}, {'V', "...-"}, {'W', ".--"}, {'X', "-..-"},
    {'Y', "-.--"}, {'Z', "--.."}, {'0', "-----"}, {'1', ".----"}, {'2', "..---"}, {'3', "...--"}, {'4', "....-"},
    {'5', "....."}, {'6', "-...."}, {'7', "--..."}, {'8', "---.."}, {'9', "----."}, {'.', ".-.-.-"}, {',', "--..--"},
    {'?', "..--.."}, {'!', "-.-.--"}, {':', "---..."}, {';', "-.-.-."}, {'=', "-...-"}, {'+', ".-.-."}, {'-', "-....-"},
    {'@', ".--.-."}, {'&', ".-..."}, {'(', "-.--."}, {')', "-.--.-"}, {'"', ".-..-."},
};

std::string EnMorseTexte(const std::string& phrase);

// Les emojis restent des emojis au milieu du morse
std::string EnMorse(const std::string& phrase) {
    std::string out, texte, emojis;
    auto ajoute = [&](const std::string& m) { if (!m.empty()) out += (out.empty() ? "" : " ") + m; };
    for (const Segment& seg : Decouper(phrase)) {
        if (seg.emoji) { ajoute(EnMorseTexte(texte)); texte.clear(); emojis += seg.s; }
        else if (seg.s.find_first_not_of(' ') == std::string::npos) texte += seg.s;
        else { ajoute(emojis); emojis.clear(); texte += seg.s; }
    }
    ajoute(emojis);
    ajoute(EnMorseTexte(texte));
    return out;
}

// Un raccourci ecrit en entier dans la phrase (« /larme ») devient son emoji, meme sans espace apres
std::string AvecRaccourcis(const std::string& phrase) {
    std::string out;
    size_t i = 0;
    while (i < phrase.size()) {
        size_t j = phrase.find(' ', i);
        if (j == std::string::npos) j = phrase.size();
        std::string mot = phrase.substr(i, j - i);
        if (!mot.empty() && mot[0] == '/') {
            const std::wstring cle = Minuscules(Wide(mot));
            bool trouve = false;
            for (const auto& r : g_raccourcis) if (Minuscules(Wide(r.abbr)) == cle) { mot = r.texte; trouve = true; break; }
            if (!trouve) for (const auto& [a, t] : g_combosClavier) if (Minuscules(Wide(a)) == cle) { mot = t; break; }
        }
        out += mot;
        if (j < phrase.size()) out += ' ';
        i = j + 1;
    }
    return out;
}

std::string EnMorseTexte(const std::string& phrase) {
    std::string out, mot;
    auto finMot = [&] {
        if (mot.empty()) return;
        if (!out.empty()) out += " / ";
        out += mot;
        mot.clear();
    };
    for (char c : Plier(phrase)) {   // sans accents ni majuscules : é devient E
        if (c == ' ' || c == '\'' || c == '\n' || c == '\t') { finMot(); continue; }
        const char C = char(std::toupper(static_cast<unsigned char>(c)));
        for (const auto& m : MORSE) {
            if (m.c == C) { if (!mot.empty()) mot += ' '; mot += m.code; break; }
        }
    }
    finMot();
    return out;
}

std::string EnBinaire(const std::string& phrase) {
    std::string out;
    for (unsigned char o : phrase) {
        if (!out.empty()) out += ' ';
        for (int b = 7; b >= 0; --b) out += ((o >> b) & 1) ? '1' : '0';
    }
    return out;
}

// Relire : si elle colle du morse ou du binaire, l'app le lit pour elle
bool QueDesSignes(const std::string& s, const char* permis) {
    if (s.empty()) return false;
    for (char c : s) if (!strchr(permis, c)) return false;
    return true;
}
std::string LireMorse(const std::string& s) {
    std::string out, code;
    auto lettre = [&] {
        if (code.empty()) return;
        for (const auto& m : MORSE) if (code == m.code) { out += m.c; break; }
        code.clear();
    };
    for (char c : s) {
        if (c == '.' || c == '-') code += c;
        else if (c == '/') { lettre(); if (!out.empty() && out.back() != ' ') out += ' '; }
        else lettre();
    }
    lettre();
    return out;
}
std::string LireBinaire(const std::string& s) {
    std::string out;
    int bits = 0, n = 0;
    for (char c : s) {
        if (c != '0' && c != '1') continue;
        bits = (bits << 1) | (c - '0');
        if (++n == 8) { out += char(bits); bits = 0; n = 0; }
    }
    return out;
}

// Les etageres : des phrases choisies, a cliquer (le Belter ne se traduit pas tout seul)
struct Phrase { const char* texte; const char* sens; };
const Phrase ETAGERE_MORSE[] = {
    {"SOS", "au secours"}, {"Salut", ""}, {"Merci", ""}, {"Bisous", ""}, {"Je t'aime", ""},
};
const Phrase ETAGERE_MORSE_EN[] = {
    {"SOS", "help"}, {"Hello", ""}, {"Thank you", ""}, {"Kisses", ""}, {"I love you", ""},
};
const Phrase ETAGERE_BELTER[] = {   // quelques mots de Belter (The Expanse)
    {"Mi du ámolof to.", "je t'aime"}, {"kori mi", "mon cœur"},
    {"kowltim", "toujours"}, {"gufovedi", "belle"}, {"kopeng", "amie"}, {"da nax xiya", "cette nuit"},
    {"Oye", "salut"}, {"Oyedeng", "au revoir"}, {"fodagut", "s'il te plaît"},
};
const Phrase ETAGERE_BELTER_EN[] = {   // meme ordre
    {"Mi du ámolof to.", "I love you"}, {"kori mi", "my heart"},
    {"kowltim", "always"}, {"gufovedi", "beautiful"}, {"kopeng", "friend"}, {"da nax xiya", "tonight"},
    {"Oye", "hi"}, {"Oyedeng", "goodbye"}, {"fodagut", "please"},
};
static_assert(std::size(ETAGERE_BELTER_EN) == std::size(ETAGERE_BELTER));

int g_modeCode = 0;          // 0 morse, 1 binaire
int g_etagere = 0;
char g_phrase[512] = "";
char g_codeAbbr[64] = "";
char g_dicoBelter[128] = "";

// Une ligne d'etagere : la phrase (et son code), son sens ; clic = elle part, clic droit = un raccourci
void LignePhrase(int id, const std::string& envoyee, const char* montre, const char* sens, const char* code = nullptr) {
    ImGui::PushID(id);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float h1 = ImGui::GetFrameHeight();
    const float ligne = code ? h1 + ImGui::GetTextLineHeight() : h1;   // le code sur sa propre ligne, en dessous
    if (ImGui::Selectable("##p", false, 0, ImVec2(0, ligne))) Taper(envoyee);
    if (ImGui::IsItemHovered() && !ImGui::IsPopupOpen("##menu")) ImGui::SetTooltip("%s", envoyee.c_str());
    if (ImGui::BeginPopupContextItem("##menu")) {
        if (ImGui::MenuItem(T("Créer un raccourci", "Create a shortcut"))) {
            strncpy_s(g_rTexte, envoyee.c_str(), _TRUNCATE);
            strncpy_s(g_rAbbr, "/", _TRUNCATE);
            g_rEdition = -1;
            g_morsePage = false;
            g_reglages = true;
            g_focusAbbr = true;
            SetForegroundWindow(g_hwnd);
        }
        ImGui::EndPopup();
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = a.y + (h1 - ImGui::GetTextLineHeight()) * 0.5f;
    const float largeur = ImGui::GetContentRegionAvail().x;
    dl->AddText(ImVec2(a.x + 4.0f * S(), y), U32(C_CYAN), montre);
    if (sens && *sens) {
        const float w = ImGui::CalcTextSize(sens).x;
        dl->AddText(ImVec2(a.x + largeur - w - 4.0f * S(), y), U32(C_DIM), sens);
    }
    if (code) {   // coupe au bord, avec « … » (le texte debordait du cadre, vu le 04/12/2026)
        std::string t = code;
        const float place = largeur - 8.0f * S();
        if (ImGui::CalcTextSize(t.c_str()).x > place) {
            while (!t.empty() && ImGui::CalcTextSize((t + "…").c_str()).x > place) {
                t.pop_back();
                while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
            }
            t += "…";
        }
        dl->AddText(ImVec2(a.x + 4.0f * S(), y + ImGui::GetTextLineHeight()), U32(C_DIM), t.c_str());
    }
    ImGui::PopID();
}

// Un texte qui peut contenir des emojis, a la ligne, avec les emojis en couleurs
void TexteAvecEmojis(const std::string& texte) {
    const float h = ImGui::GetTextLineHeight(), t = std::floor(h * 1.15f);
    const float largeur = ImGui::GetContentRegionAvail().x;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float x = 0, y = 0;
    auto place = [&](float w) { if (x + w > largeur && x > 0) { x = 0; y += t + 2.0f * S(); } };
    for (const Segment& seg : Decouper(texte)) {
        if (seg.emoji) {
            place(t);
            DessinerImage(dl, seg.s, ImVec2(o.x + x, o.y + y), t);
            x += t + 2.0f * S();
            continue;
        }
        for (size_t i = 0; i < seg.s.size();) {
            size_t j = seg.s.find(' ', i);
            j = j == std::string::npos ? seg.s.size() : j + 1;
            const std::string mot = seg.s.substr(i, j - i);
            const float w = ImGui::CalcTextSize(mot.c_str()).x;
            place(w);
            dl->AddText(ImVec2(o.x + x, o.y + y + (t - h) * 0.5f), U32(C_CYAN), mot.c_str());
            x += w;
            i = j;
        }
    }
    ImGui::Dummy(ImVec2(largeur, y + t));
}

void PageMorse() {
    const ImGuiStyle& st = ImGui::GetStyle();
    // Traduire une phrase
    ImGui::BeginChild("##traduire", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("TRADUIRE", "TRANSLATE"));
    float wModes = 0;
    const char* binaire = T("BINAIRE", "BINARY");
    for (const char* m : {"MORSE", binaire}) wModes += ImGui::CalcTextSize(m).x + st.FramePadding.x * 2;
    wModes += st.ItemSpacing.x;
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - wModes);
    const float yModes = ImGui::GetCursorPosY() - st.FramePadding.y;
    ImGui::SetCursorPosY(yModes);
    if (BoutonChoix("MORSE", g_modeCode == 0)) { g_modeCode = 0; EcrireNombre(L"mode_code", 0); }
    ImGui::SameLine();
    ImGui::SetCursorPosY(yModes);
    if (BoutonChoix(binaire, g_modeCode == 1)) { g_modeCode = 1; EcrireNombre(L"mode_code", 1); }
    const char* coller = T("COLLER", "PASTE");
    const float wColler = ImGui::CalcTextSize(coller).x + st.FramePadding.x * 2;
    Champ("##phrase", T("ta phrase, ou du morse à relire", "your sentence, or morse to read back"), g_phrase, sizeof(g_phrase),
          ImGui::GetContentRegionAvail().x - wColler - st.ItemSpacing.x);
    ImGui::SameLine();
    if (ImGui::Button(coller)) {   // pour relire un morse recu, sans clavier
        if (const char* c = ImGui::GetClipboardText()) {
            ImGui::ClearActiveID();
            strncpy_s(g_phrase, c, _TRUNCATE);
        }
    }
    const std::string phrase = AvecRaccourcis(g_phrase);
    std::string code, lu;
    std::string sansEmojis;
    for (const Segment& seg : Decouper(phrase)) if (!seg.emoji) sansEmojis += seg.s;
    if (QueDesSignes(sansEmojis, ".-/ ") && sansEmojis.find_first_of(".-") != std::string::npos) {
        std::string morceau;
        for (const Segment& seg : Decouper(phrase)) {
            if (!seg.emoji) { morceau += seg.s; continue; }
            const std::string m = LireMorse(morceau);
            if (!m.empty()) lu += m + " ";
            morceau.clear();
            lu += seg.s;
        }
        const std::string m = LireMorse(morceau);
        if (!m.empty()) lu += (lu.empty() ? "" : " ") + m;
    }
    else if (QueDesSignes(phrase, "01 ") && phrase.size() >= 8) lu = LireBinaire(phrase);
    else if (!phrase.empty()) code = g_modeCode == 0 ? EnMorse(phrase) : EnBinaire(phrase);
    if (!lu.empty()) {
        ImGui::TextDisabled("%s", T("LU", "READS"));
        ImGui::SameLine();
        TexteAvecEmojis(lu);
    } else if (!code.empty()) {
        TexteAvecEmojis(code);
        if (ImGui::Button(T("ENVOYER", "SEND"))) Taper(code);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Dans la fenêtre où tu écrivais", "To the window you were typing in"));
        ImGui::SameLine();
        if (ImGui::Button(T("COPIER", "COPY"))) ImGui::SetClipboardText(code.c_str());
        // Son raccourci a elle, pour cette phrase
        const char* creer = T("CRÉER LE RACCOURCI", "CREATE SHORTCUT");
        const float wBtn = ImGui::CalcTextSize(creer).x + st.FramePadding.x * 2;
        ImGui::SameLine();
        const bool entree = Champ("##codeAbbr", "/morse1", g_codeAbbr, sizeof(g_codeAbbr),
                                  ImGui::GetContentRegionAvail().x - wBtn - st.ItemSpacing.x, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((ImGui::Button(creer) || entree) && g_codeAbbr[0]) {
            std::string a = g_codeAbbr;
            a.erase(std::remove(a.begin(), a.end(), ' '), a.end());
            if (!a.empty()) { AjouterRaccourci(a, code); g_codeAbbr[0] = 0; }
        }
    } else {
        ImGui::TextDisabled("%s", T("Écris une phrase : elle se traduit pendant que tu tapes.",
                                    "Write a sentence: it translates as you type."));
    }
    ImGui::EndChild();

    // Les etageres
    ImGui::BeginChild("##etageres", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(Col(C_SECTION), "%s", T("ÉTAGÈRES", "SHELVES"));
    const char* const etageres[] = {"MORSE", "BELTER", binaire};
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        if (BoutonChoix(etageres[i], g_etagere == i)) { g_etagere = i; EcrireNombre(L"etagere", i); }
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(st.ItemSpacing.x, 2.0f * S()));
    int id = 0;
    if (g_etagere == 0) {
        for (const Phrase& p : g_en ? ETAGERE_MORSE_EN : ETAGERE_MORSE) {
            const std::string code = EnMorse(p.texte);
            LignePhrase(id++, code, p.texte, p.sens, code.c_str());
        }
    } else if (g_etagere == 1) {
        for (const Phrase& p : g_en ? ETAGERE_BELTER_EN : ETAGERE_BELTER) LignePhrase(id++, p.texte, p.texte, p.sens);
        // Le dictionnaire entier : on cherche en francais, en anglais ou en belter (en anglais : sans le francais)
        ImGui::PopStyleVar();
        ImGui::Spacing();
        ImGui::TextColored(Col(C_SECTION), T("DICTIONNAIRE  ·  %d mots", "DICTIONARY  ·  %d words"), int(std::size(DICO_BELTER)));
        Champ("##dico", T("chercher : amour, cœur, love, kopeng", "search: love, heart, friend, kopeng"), g_dicoBelter, sizeof(g_dicoBelter), -1);
        static std::vector<std::array<std::string, 3>> plies;   // belter, francais, anglais, plies une fois
        if (plies.empty()) {
            for (const MotBelter& m : DICO_BELTER) plies.push_back({" " + Plier(m.belter), " " + Plier(m.fr), " " + Plier(m.en)});
        }
        static std::vector<std::pair<int, int>> trouves;   // score, indice ; refait seulement quand la recherche change
        static std::string derniere = "\x01";
        static int version = 0;
        const bool changee = derniere != g_dicoBelter || version != g_indexVersion;
        if (changee) { derniere = g_dicoBelter; version = g_indexVersion; trouves.clear(); }
        const size_t sens = g_en ? 2 : 1;   // la colonne de la langue affichee
        const std::vector<std::string> mots = changee ? Couper(Plier(g_dicoBelter), ' ') : std::vector<std::string>{};
        for (int i = 0; changee && i < int(std::size(DICO_BELTER)); ++i) {
            int score = 0;
            bool ok = true;
            for (const std::string& m : mots) {
                if (plies[size_t(i)][0].rfind(" " + m, 0) == 0) score += 0;
                else if (plies[size_t(i)][sens].rfind(" " + m, 0) == 0) score += 0;   // « amour » : ámolof d'abord
                else if (DebutDeMot(plies[size_t(i)][sens], m)) score += 1;
                else if (DebutDeMot(plies[size_t(i)][0], m)) score += 1;
                else if (!g_en && DebutDeMot(plies[size_t(i)][2], m)) score += 2;
                else { ok = false; break; }
            }
            if (ok) trouves.push_back({score, i});
        }
        if (changee) std::stable_sort(trouves.begin(), trouves.end(), [](auto& a, auto& b) { return a.first < b.first; });
        const float h = ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() + 2.0f * S();
        ImGui::BeginChild("##dicoListe", ImVec2(0, h * 6), ImGuiChildFlags_None);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(st.ItemSpacing.x, 2.0f * S()));
        ImGuiListClipper clip;
        clip.Begin(int(trouves.size()), h);
        while (clip.Step()) {
            for (int v = clip.DisplayStart; v < clip.DisplayEnd; ++v) {
                const MotBelter& m = DICO_BELTER[trouves[size_t(v)].second];
                const std::string sous = std::string(m.en) + (m.nature[0] ? "  (" + std::string(m.nature) + ")" : "");
                // en anglais, le sens est deja sur la ligne du dessous
                LignePhrase(1000 + trouves[size_t(v)].second, m.belter, m.belter, g_en ? "" : m.fr, sous.c_str());
            }
        }
        ImGui::PopStyleVar();
        ImGui::EndChild();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(st.ItemSpacing.x, 2.0f * S()));
    } else {
        for (const char* p : {T("Salut", "Hello"), T("Je t'aime", "I love you")}) {
            const std::string code = EnBinaire(p);
            LignePhrase(id++, code, p, "", code.c_str());
        }
    }
    ImGui::PopStyleVar();
    ImGui::TextDisabled("%s", T("Clic : elle part. Clic droit : un raccourci pour elle.", "Click: send it. Right-click: make a shortcut."));
    ImGui::EndChild();
}

void DrawUi() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("##smileys", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoBringToFrontOnFocus);
    Entete();
    if (g_reglages) {
        PageReglages();
    } else if (g_morsePage) {
        PageMorse();
    } else {
        LigneDernier();
        BlocRecherche();
        BlocPreferes();
        BlocCombos();
        BlocFamilles();
    }
    Pied();
    g_wantClientH = ImGui::GetCursorPosY() + ImGui::GetStyle().WindowPadding.y - ImGui::GetStyle().ItemSpacing.y;
    ImGui::End();
    if (!g_bulleEssai.empty()) {
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 40.0f, vp->Pos.y + 120.0f));
        BulleMixte(g_bulleEssai);
    }
}

// ---------- La fenetre ----------

void TrayAdd() {
    g_tray = {};
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_hwnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAY;
    g_tray.hIcon = g_iconSmall;
    wcscpy_s(g_tray.szTip, L"Pixel Neon Smileys");
    Shell_NotifyIconW(NIM_ADD, &g_tray);
}

void Montrer() {
    ShowWindow(g_hwnd, SW_SHOW);
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
}

void TrayMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, g_en ? L"Open" : L"Ouvrir");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 2, g_en ? L"Quit" : L"Quitter");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g_hwnd);
    const int choix = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
    if (choix == 1) Montrer();
    if (choix == 2) DestroyWindow(g_hwnd);
}

void ResizeClient(HWND hwnd, UINT dpi) {
    RECT r{0, 0, int(MulDiv(BASE_WIDTH, dpi, 96) * g_uiScale), int(MulDiv(BASE_HEIGHT, dpi, 96) * g_uiScale)};
    AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtrW(hwnd, GWL_STYLE)), FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
        w = std::min<int>(w, mi.rcWork.right - mi.rcWork.left);
        h = std::min<int>(h, mi.rcWork.bottom - mi.rcWork.top);
    }
    SetWindowPos(hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

const UINT_PTR TIMER_DRAW = 2;
const UINT_PTR TIMER_AHK = 3;   // son script tourne-t-il encore ? toutes les deux secondes
bool g_rendering = false;

// Comme Steady Frame : la hauteur suit le contenu, et seule l'image a la bonne taille part a l'ecran
void RenderFrame() {
    if (g_rendering || !g_swap || !ImGui::GetCurrentContext() || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) return;
    g_rendering = true;
    if (g_pendingTheme >= 0) {
        SetTheme(g_pendingTheme);
        g_pendingTheme = -1;
    }
    if (g_pendingResize) {
        g_pendingResize = false;
        ApplyTheme(GetDpiForWindow(g_hwnd) / 96.0f);
        ResizeClient(g_hwnd, GetDpiForWindow(g_hwnd));
    }
    if (g_planche.cell != TailleEmoji()) PlancheConstruire(TailleEmoji());   // l'echelle a change : des emojis nets
    static int s_lastShown = -1;
    int lastWant = -1;
    for (int pass = 0; pass < 4; ++pass) {
        if (g_resizeW && g_resizeH) {
            CleanupRenderTarget();
            g_swap->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeW = g_resizeH = 0;
            CreateRenderTarget();
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        DrawUi();
        ImGui::Render();
        RECT cr;
        GetClientRect(g_hwnd, &cr);
        const int want = int(g_wantClientH + 0.5f);
        const bool wrongSize = want > 50 && std::abs(want - int(cr.bottom)) > 2;
        if (pass == 3 || (!wrongSize && (want == lastWant || want == s_lastShown))) { s_lastShown = want; break; }
        lastWant = want;
        if (wrongSize) {
            RECT wr;
            GetWindowRect(g_hwnd, &wr);
            int h = (wr.bottom - wr.top) + (want - cr.bottom);
            int top = wr.top;
            MONITORINFO mi{sizeof(mi)};
            if (GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
                h = std::min<int>(h, mi.rcWork.bottom - mi.rcWork.top);
                if (top + h > mi.rcWork.bottom) top = mi.rcWork.bottom - h;
            }
            SetWindowPos(g_hwnd, nullptr, wr.left, top, wr.right - wr.left, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        }
    }
    const ImVec4 bg = Col(C_BG);
    const float clear[4] = {bg.x, bg.y, bg.z, 1.0f};
    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
    g_context->ClearRenderTargetView(g_rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_swap->Present(0, 0);
    if (!g_essaiJournal.empty()) {
        HANDLE h = CreateFileW(g_essaiJournal.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) { DWORD e = 0; WriteFile(h, g_rTexte, DWORD(strlen(g_rTexte)), &e, nullptr); CloseHandle(h); }
    }
    g_rendering = false;
}

// Une capture de la fenetre en PNG, sans toucher a l'ecran (--screenshot <png>) : pour les verifications
bool Capture(const std::wstring& chemin) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    D3D11_TEXTURE2D_DESC d;
    back->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> copie;
    if (FAILED(g_device->CreateTexture2D(&d, nullptr, &copie))) { back->Release(); return false; }
    g_context->CopyResource(copie.Get(), back);
    back->Release();
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(g_context->Map(copie.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    ComPtr<IWICBitmap> bmp;
    bool ok = SUCCEEDED(g_planche.wic->CreateBitmapFromMemory(d.Width, d.Height, GUID_WICPixelFormat32bppRGBA, m.RowPitch,
                                                               m.RowPitch * d.Height, static_cast<BYTE*>(m.pData), &bmp));
    g_context->Unmap(copie.Get(), 0);
    if (!ok) return false;
    ComPtr<IWICStream> flux;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> img;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(g_planche.wic->CreateStream(&flux)) || FAILED(flux->InitializeFromFilename(chemin.c_str(), GENERIC_WRITE)) ||
        FAILED(g_planche.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(flux.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&img, nullptr)) ||
        FAILED(img->Initialize(nullptr)) || FAILED(g_planche.wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(bmp.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(img->WriteSource(conv.Get(), nullptr)) || FAILED(img->Commit()) || FAILED(enc->Commit()))
        return false;
    return true;
}

}  // namespace
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
namespace {

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    if (msg == g_taskbarCreated && g_taskbarCreated) {
        TrayAdd();
        return 0;
    }
    switch (msg) {
    case WM_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) Montrer();
        if (LOWORD(lp) == WM_RBUTTONUP) TrayMenu();
        return 0;
    case WM_DPICHANGED: {
        if (ImGui::GetCurrentContext()) ApplyTheme(HIWORD(wp) / 96.0f);
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            g_resizeW = LOWORD(lp);
            g_resizeH = HIWORD(lp);
            RenderFrame();
        }
        return 0;
    case WM_ENTERSIZEMOVE:
        SetTimer(hwnd, TIMER_DRAW, 16, nullptr);
        return 0;
    case WM_EXITSIZEMOVE:
        KillTimer(hwnd, TIMER_DRAW);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_DRAW) RenderFrame();
        if (wp == TIMER_AHK) VerifierAhk();
        return 0;
    case WM_MOUSEACTIVATE:   // un clic ne vole pas la main a la fenetre ou l'on ecrit : les emojis partent sans delai
        // La barre de titre reste normale : sinon le bouton Reduire ne faisait rien
        if (LOWORD(lp) == HTCLIENT) return MA_NOACTIVATE;
        break;
    case WM_QUITTER:   // --quitter : une autre copie demande de partir (pour recompiler)
        DestroyWindow(hwnd);
        return 0;
    case WM_SYSCOMMAND:   // reduire la range pres de l'horloge, la croix ferme l'app
        if ((wp & 0xfff0) == SC_MINIMIZE) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        if ((wp & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &g_tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
    const bool cache = cmd && wcsstr(cmd, L"--tray");
    std::wstring capture;
    if (cmd) {
        if (const wchar_t* at = wcsstr(cmd, L"--screenshot ")) {
            capture = at + 13;
            capture.erase(std::remove(capture.begin(), capture.end(), L'"'), capture.end());
        }
    }
    g_reglages = cmd && wcsstr(cmd, L"--reglages");
    g_morsePage = cmd && wcsstr(cmd, L"--morse");
    // Les arguments des captures, avec leurs guillemets bien lus (le morse contient « -- »)
    std::wstring phraseArg, bulleArg, chercherArg;
    {
        int argc = 0;
        if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
            for (int i = 1; i < argc; ++i) {
                const std::wstring a = argv[i];
                if (a.rfind(L"--phrase=", 0) == 0) phraseArg = a.substr(9);
                else if (a.rfind(L"--bulle=", 0) == 0) bulleArg = a.substr(8);
                else if (a.rfind(L"--chercher=", 0) == 0) chercherArg = a.substr(11);
                else if (a.rfind(L"--dico=", 0) == 0) strncpy_s(g_dicoBelter, Utf8(a.substr(7)).c_str(), _TRUNCATE);
                else if (a.rfind(L"--etagere=", 0) == 0) g_etagere = std::clamp(_wtoi(a.c_str() + 10), 0, 2);
            }
            LocalFree(argv);
        }
    }
    if (!phraseArg.empty()) strncpy_s(g_phrase, Utf8(phraseArg).c_str(), _TRUNCATE);
    g_bulleEssai = Utf8(bulleArg);
    const std::string rechercheArg = Utf8(chercherArg);
    const char* recherche = rechercheArg.empty() ? nullptr : rechercheArg.c_str();
    if (cmd && wcsstr(cmd, L"--quitter")) {
        if (HWND other = FindWindowW(APP_CLASS, nullptr)) PostMessageW(other, WM_QUITTER, 0, 0);
        return 0;
    }
    HANDLE single = capture.empty() ? CreateMutexW(nullptr, TRUE, APP_MUTEX) : nullptr;
    if (single && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(APP_CLASS, nullptr)) {
            ShowWindow(other, SW_SHOW);
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // La fenetre ou l'on ecrivait avant d'ouvrir celle-ci
    g_cible = GetForegroundWindow();
    if (g_cible && FenetreDuSysteme(g_cible)) g_cible = nullptr;

    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_dir = exe;
    g_dir.resize(g_dir.find_last_of(L'\\'));
    // Les reglages : a cote de l'exe s'il y en a deja un (version de travail), sinon dans %LOCALAPPDATA%
    g_dataDir = g_dir;
    if (GetFileAttributesW((g_dir + L"\\settings.ini").c_str()) == INVALID_FILE_ATTRIBUTES) {
        wchar_t* local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
            g_dataDir = std::wstring(local) + L"\\Pixel Neon Smileys";
            CreateDirectoryW(g_dataDir.c_str(), nullptr);
            CoTaskMemFree(local);
        }
    }
    g_ini = g_dataDir + L"\\settings.ini";
    PreparerIni();
    {
        const int ui = LireNombre(L"ui_scale", 100);
        g_uiScale = ui == 150 ? 1.5f : ui == 125 ? 1.25f : 1.0f;
    }
    g_fois = std::clamp(LireNombre(L"fois", 1), 1, 10);
    g_famille = std::clamp(LireNombre(L"famille", 0), 0, int(std::size(FAMILLES)) - 1);
    g_peau = std::clamp(LireNombre(L"peau", 0), 0, 5);
    g_modeCode = std::clamp(LireNombre(L"mode_code", 0), 0, 1);
    if (!(cmd && wcsstr(cmd, L"--etagere="))) g_etagere = std::clamp(LireNombre(L"etagere", 0), 0, 2);
    g_topmost = LireNombre(L"topmost", 0) != 0;
    g_preferes = Couper(Utf8(LireTexte(L"preferes", Wide(PREFERES_DEFAUT).c_str())), '|');
    if (recherche) strncpy_s(g_recherche, recherche, _TRUNCATE);
    g_langue = std::clamp(LireNombre(L"langue", 0), 0, 2);
    if (cmd && wcsstr(cmd, L"--lang=en")) g_langue = 2;   // pour les captures, sans toucher aux reglages
    if (cmd && wcsstr(cmd, L"--lang=fr")) g_langue = 1;
    AppliquerLangue();
    PreparerIndex();
    g_rActifs = LireNombre(L"raccourcis_actifs", 1) != 0;
    if (cmd && wcsstr(cmd, L"--essai-champ")) { g_essaiChamp = 3; g_essaiJournal = g_dataDir + L"\\essai-champ.txt"; g_reglages = true; }
    g_ignorerAhk = cmd && wcsstr(cmd, L"--sans-ahk");   // pour les essais : ignorer son script
    g_accentsClaude = LireNombre(L"accents_claude", 0) != 0;
    if (cmd && wcsstr(cmd, L"--accents-partout")) {      // pour les essais : les accents dans toutes les fenetres
        g_accentsPartout = true;
        g_journalAccents = g_dataDir + L"\\accents-essai.log";
    }
    ChargerRaccourcis();
    ChargerCombos();

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (!PlancheInit()) return 1;
    HANDLE filDessin = CreateThread(nullptr, 0, FilDessin, nullptr, 0, nullptr);
    SetThreadPriority(filDessin, THREAD_PRIORITY_BELOW_NORMAL);   // la fenetre et le clavier d'abord
    auto finDessin = [&] {
        { std::lock_guard<std::mutex> lock(g_dessinMutex); g_dessinFin = true; }
        g_dessinCv.notify_all();
        if (filDessin) { WaitForSingleObject(filDessin, 2000); CloseHandle(filDessin); filDessin = nullptr; }
    };
    // Son icone (la bulle au coeur) ; SetTheme la remplace par celle du theme choisi
    g_iconBig = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    g_iconSmall = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g_iconBig;
    wc.hIconSm = g_iconSmall;
    wc.lpszClassName = capture.empty() ? APP_CLASS : L"PixelNeonSmileysCapture";
    RegisterClassExW(&wc);

    // NOACTIVATE : comme le panneau emoji de Windows, elle ne prend pas la main quand on la clique.
    // APPWINDOW : elle garde quand meme son bouton dans la barre des taches.
    g_hwnd = CreateWindowExW(capture.empty() ? WS_EX_NOACTIVATE | WS_EX_APPWINDOW : WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName,
                             L"Pixel Neon Smileys", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             CW_USEDEFAULT, CW_USEDEFAULT, BASE_WIDTH, BASE_HEIGHT, nullptr, nullptr, inst, nullptr);
    ResizeClient(g_hwnd, GetDpiForWindow(g_hwnd));
    if (!CreateDeviceD3D(g_hwnd)) {
        CleanupDeviceD3D();
        return 1;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    g_font = LoadFont(io);
    SetTheme(SavedTheme());
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    // La capture : la fenetre se dessine hors de l'ecran, sans prendre le clavier, puis s'en va
    if (!capture.empty()) {
        SetWindowPos(g_hwnd, nullptr, -20000, -20000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        // La capture attend que le fil de dessin ait tout prepare (15 s au plus)
        for (int i = 0; i < 1500; ++i) {
            RenderFrame();
            bool vide;
            { std::lock_guard<std::mutex> lock(g_dessinMutex); vide = g_aDessiner.empty() && g_dessines.empty(); }
            if (vide && i > 5) break;
            Sleep(10);
        }
        for (int i = 0; i < 3; ++i) RenderFrame();
        // --mesure : le temps d'une image pendant qu'on tape « coeur, chat, café » lettre par lettre
        if (cmd && wcsstr(cmd, L"--mesure")) {
            const std::string mot = "coeur, chat, café";
            LARGE_INTEGER f, t0, t1;
            QueryPerformanceFrequency(&f);
            std::string journal;
            for (size_t n = 1; n <= mot.size(); ++n) {
                if ((static_cast<unsigned char>(mot[n - 1]) & 0xC0) == 0xC0) continue;   // une lettre entiere
                strncpy_s(g_recherche, mot.substr(0, n).c_str(), _TRUNCATE);
                QueryPerformanceCounter(&t0);
                RenderFrame();
                QueryPerformanceCounter(&t1);
                char l[96];
                std::snprintf(l, sizeof(l), "%-20s %6.1f ms\n", g_recherche, (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart);
                journal += l;
            }
            const std::wstring chemin = capture + L".mesure.txt";
            HANDLE h = CreateFileW(chemin.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) { DWORD e = 0; WriteFile(h, journal.data(), DWORD(journal.size()), &e, nullptr); CloseHandle(h); }
        }
        const bool ok = Capture(capture);
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        CleanupDeviceD3D();
        finDessin();
        return ok ? 0 : 2;
    }

    if (!cache) Montrer();
    g_autostart = AutostartOn();
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_hwnd, g_taskbarCreated, MSGFLT_ALLOW, nullptr);
    TrayAdd();
    g_fenetreApp = g_hwnd;
    VerifierAhk();
    SetTimer(g_hwnd, TIMER_AHK, 2000, nullptr);
    HANDLE fil = CreateThread(nullptr, 0, FilCrochets, nullptr, 0, &g_filCrochet);
    HWINEVENTHOOK crochet = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, SurPremierPlan, 0, 0,
                                            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (g_topmost) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    // Cachee, elle dort ; visible, 30 images par seconde au plus
    bool done = false;
    ULONGLONG lastFrame = 0;
    while (!done) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) done = true;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (done) break;
        if (!IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) {
            WaitMessage();
            continue;
        }
        const ULONGLONG now = GetTickCount64();
        if (now - lastFrame < 33) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(33 - (now - lastFrame)), QS_ALLINPUT);
            continue;
        }
        lastFrame = now;
        RenderFrame();
    }

    if (crochet) UnhookWinEvent(crochet);
    if (fil) {
        PostThreadMessageW(g_filCrochet, WM_QUIT, 0, 0);
        WaitForSingleObject(fil, 1000);
        CloseHandle(fil);
    }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    finDessin();
    CloseHandle(single);
    return 0;
}
