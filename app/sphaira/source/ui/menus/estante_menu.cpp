// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/menus/estante_menu.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nvg_util.hpp"
#include "ui/option_box.hpp"
#include "nexus/file_manager_core.hpp"
#include "nexus_traduccion.hpp"
#include "app.hpp"
#include "log.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace sphaira::ui::menu::estantemenu {
namespace {
// El juego que quedó en la ranura. Abrir un juego cierra Nexus, así que se guarda antes.
constexpr const char* kRanura = "sdmc:/config/nexusmanager/estante.txt";
// El ambiente elegido con X.
constexpr const char* kAmbiente = "sdmc:/config/nexusmanager/estante-ambiente.txt";
// Cómo se presentan los juegos, elegido con arriba y abajo.
constexpr const char* kMovimiento = "sdmc:/config/nexusmanager/estante-movimiento.txt";
// Si la consola no abrió el juego en este tiempo, se vuelve al estante.
constexpr double kEsperaMaxima = 15;

double Ahora() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

u64 LeerRanura() {
    char l[32]{};
    if (FILE* f = std::fopen(kRanura, "rb")) { if (!std::fgets(l, sizeof(l), f)) l[0] = 0; std::fclose(f); }
    return std::strtoull(l, nullptr, 16);
}

// Lo elegido la última vez; el primero si no hay nada guardado o no vale.
template <typename T> T Leer(const char* ruta) {
    int n = 0;
    if (FILE* f = std::fopen(ruta, "rb")) { if (std::fscanf(f, "%d", &n) != 1) n = 0; std::fclose(f); }
    return n > 0 && n < int(T::Total) ? T(n) : T{};
}
template <typename T> void Anotar(const char* ruta, T v) {
    if (FILE* f = std::fopen(ruta, "wb")) { std::fprintf(f, "%d\n", int(v)); std::fclose(f); }
}
} // namespace

Menu::Menu(Datos datos) : MenuBase("Estante", MenuFlag_None), d(std::move(datos)) {
    escena.juegos = std::move(d.juegos);
    escena.usb_state = GetPolledData().usb_state;
    escena.ambiente = Leer<estante::Ambiente>(kAmbiente);
    escena.movimiento = Leer<estante::Movimiento>(kMovimiento);
    escena.imagen = d.imagen;
    Cargar();
    Nombres();
    const u64 ranura = LeerRanura();
    Ordenar(ranura, ranura);
    ultimo = Ahora();
    // La palanca derecha gira el cartucho: elegir queda en la izquierda y la cruceta.
    SetAction(Button::DPAD_LEFT | Button::LS_LEFT, Action{[this] { if (escena.sel) { movio = true; escena.Elegir(escena.sel - 1); } }});
    SetAction(Button::DPAD_RIGHT | Button::LS_RIGHT, Action{[this] { movio = true; escena.Elegir(escena.sel + 1); }});
    Botones();
}

Menu::~Menu() {
    Soltar();
}

void Menu::Soltar() {
    if (lam.giro == lam.pieza) lam.giro = 0;   // en los realistas es la misma imagen
    for (int* i : {&lam.fondo, &lam.pieza, &lam.suelo, &lam.reflejo, &lam.giro, &lam.dorso}) { if (*i > 0) nvgDeleteImage(App::GetVg(), *i); *i = 0; }
}

void Menu::Cargar() {
    Soltar();
    if (R_FAILED(romfsInit())) { escena.ambiente = estante::Ambiente::Clasico; return; }
    const auto abre = [](const std::string& f) { return nvgCreateImage(App::GetVg(), ("romfs:/" + f).c_str(), 0); };
    if (const auto* r = estante::RealDe(escena.ambiente)) {
        const std::string n = std::string("estante/") + r->archivo;
        lam = {abre(n + ".jpg"), abre(n + "-pieza.png"), abre(n + "-suelo.png"), abre(n + "-reflejo.png")};
        lam.giro = lam.pieza; lam.dorso = abre(n + "-dorso.png");
        // Sin memoria para la foto se vuelve al Clásico, que no la necesita.
        if (lam.fondo <= 0 || lam.pieza <= 0) {
            log_write("[estante] no se pudo cargar %s\n", n.c_str());
            Soltar(); escena.ambiente = estante::Ambiente::Clasico;
        }
    }
    if (escena.ambiente == estante::Ambiente::Clasico) { lam.pieza = abre("cartucho.png"); lam.giro = abre("estante/clasico-pieza.png"); lam.dorso = abre("estante/sala-dorso.png"); }
    romfsExit();
}

void Menu::Guardar(u64 id) const {
    if (FILE* f = std::fopen(kRanura, "wb")) { if (id) std::fprintf(f, "%016lX\n", id); std::fclose(f); }
}

void Menu::Nombres() {
    if (nombres_listos) return;
    bool todos = true;
    for (auto& j : escena.juegos) {
        const auto n = d.nombre(j.id);
        if (n.empty()) { todos = false; if (j.nombre.empty()) j.nombre = TR("Cargando…"); }
        else j.nombre = n;
    }
    nombres_listos = todos;
}

// Por nombre, sin perder el elegido ni el de la ranura.
void Menu::Ordenar(u64 elegido, u64 en_ranura) {
    auto& v = escena.juegos;
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return nexus::files::Fold(a.nombre) < nexus::files::Fold(b.nombre); });
    const auto donde = [&](u64 id) { const auto it = std::find_if(v.begin(), v.end(), [&](const auto& j) { return id && j.id == id; }); return it == v.end() ? -1 : int(it - v.begin()); };
    const int e = donde(elegido);
    // Sin uno anterior, se abre en el tercero para que se vean cartuchos a los dos lados.
    escena.Iniciar(e >= 0 ? size_t(e) : std::min<size_t>(2, v.size() / 2), donde(en_ranura));
}

void Menu::Botones() {
    const bool ocupada = escena.Ocupada(), jugable = escena.Jugable();
    const auto nueva = std::to_string(ocupada) + std::to_string(jugable) + std::to_string(escena.usb_state) +
        std::to_string(escena.puesto) + "/" + std::to_string(escena.sel);
    if (nueva == firma) return;
    firma = nueva;
    // Mientras entra o sale un cartucho, los botones no hacen nada.
    const char* a = escena.puesto == int(escena.sel) ? TR("Volver a jugar") : TR("Jugar");
    const auto jugar = [this] {
        if (escena.Ocupada()) return;
        if (escena.usb_state != 1) { App::Notify(TR("Conecta el USB primero.")); return; }
        if (!escena.Jugable()) { App::Notify(TR("Está en otro USB · conéctalo para jugarlo")); return; }
        escena.Jugar();
    };
    SetAction(Button::A, jugable ? Action{a, jugar} : Action{jugar});
    SetAction(Button::B, Action{TR("Volver"), [this] { if (!escena.Ocupada()) SetPop(); }});
    if (escena.puesto >= 0 && escena.usb_state == 1)
        SetAction(Button::Y, Action{TR("Sacar"), [this] { if (escena.Sacar()) Guardar(0); }});
    else RemoveAction(Button::Y);
    SetAction(Button::X, Action{TR("Ambiente"), [this] {
        if (!escena.OtroAmbiente()) return;
        Cargar();
        Anotar(kAmbiente, escena.ambiente);
    }});
    const auto mueve = [this](int paso) { if (escena.OtroMovimiento(paso)) Anotar(kMovimiento, escena.movimiento); };
    SetAction(Button::DPAD_DOWN, Action{TR("Movimiento"), [mueve] { mueve(1); }});
    SetAction(Button::DPAD_UP, Action{[mueve] { mueve(-1); }});
    // La palanca se lee en Update; tocar la ayuda en la pantalla le da media vuelta.
    if (escena.puesto != int(escena.sel)) SetAction(Button::RS_ANY, Action{TR("Girar"), [this] { if (!con_palanca) escena.MediaVuelta(); }});
    else RemoveAction(Button::RS_ANY);
    SetAction(Button::START, Action{[this] { if (!escena.Ocupada()) App::Exit(); }});
    SetSubHeading(std::to_string(escena.juegos.empty() ? 0 : escena.sel + 1) + " / " + std::to_string(escena.juegos.size()));
}

void Menu::Abrir() {
    if (escena.sel >= escena.juegos.size()) { escena.NoAbrio(); return; }
    const auto id = escena.juegos[escena.sel].id;
    const auto aviso = d.preparar(id);
    if (aviso.texto.empty()) { Lanzar(id); return; }
    if (!aviso.intentar) {
        escena.NoAbrio();
        App::Push<OptionBox>(aviso.texto, TR("Entendido"), [](auto) {});
        return;
    }
    App::Push<OptionBox>(aviso.texto, TR("Volver"), TR("Abrir igual"), 0, [this, id](auto r) {
        if (r && *r == 1) Lanzar(id); else escena.NoAbrio();
    });
}

void Menu::Lanzar(u64 id) {
    Guardar(id);
    const auto rc = appletRequestLaunchApplication(id, nullptr);
    log_write("[estante] abrir %016lX: 0x%X\n", id, rc);
    if (R_SUCCEEDED(rc)) { pedido = Ahora(); return; }
    Guardar(0);
    escena.NoAbrio();
    App::PushErrorBox(rc, TR("No se pudo abrir el juego. Ábrelo desde el HOME."));
}

void Menu::Update(Controller* c, TouchInfo* touch) {
    const double ahora = Ahora();
    const float dt = std::clamp(float(ahora - ultimo), 0.f, 0.05f);
    ultimo = ahora;
    escena.usb_state = GetPolledData().usb_state;
    if (!nombres_listos && !escena.Ocupada()) {
        const auto antes = escena.juegos[escena.sel].id;
        const u64 ranura = escena.puesto >= 0 ? escena.juegos[size_t(escena.puesto)].id : 0;
        Nombres();
        if (nombres_listos) d.al_dia(escena.juegos, true);   // el peso se busca por el nombre
        // Llegaron todos y todavía no tocó nada: recién ahí se ordena.
        if (nombres_listos && !movio) Ordenar(antes, ranura);
    }
    if (!escena.Ocupada()) d.al_dia(escena.juegos, false);
    Botones();
    const auto p = padGetStickPos(&App::GetApp()->m_pad, 1);
    float x = float(p.x) / JOYSTICK_MAX, y = float(p.y) / JOYSTICK_MAX;
    // Cerca del centro no cuenta: una palanca gastada no debe moverlo sola.
    const float fuerza = std::hypot(x, y), util = HasFocus() ? std::clamp((fuerza - 0.2f) / 0.75f, 0.f, 1.f) : 0;
    con_palanca = util > 0;
    x = con_palanca ? x / fuerza * util : 0; y = con_palanca ? y / fuerza * util : 0;
    escena.Palanca(x, y);
    MenuBase::Update(c, touch);
    if (ShouldPop()) return;

    if (HasFocus() && !escena.Ocupada()) {
        // Arrastrar: un cartucho por cada tramo.
        if (touch->is_touching && touch->is_scroll && touch->initial.y >= 216 && touch->initial.y < 624) {
            if (!arrastra) { arrastra = true; arrastra_desde = escena.sel; }
            const int pasos = int(std::lround((float(touch->initial.x) - float(touch->cur.x)) / 162.f));
            movio = true;
            escena.Elegir(size_t(std::clamp(int(arrastra_desde) + pasos, 0, int(escena.juegos.size()) - 1)));
        } else arrastra = false;
        if (touch->is_clicked) {
            if (const int i = escena.Bajo(touch->cur.x, touch->cur.y); i >= 0) {
                movio = true;
                if (size_t(i) == escena.sel) FireAction(Button::A); else escena.Elegir(size_t(i));
            }
        }
    }
    escena.Paso(dt);
    if (escena.TocaAbrir()) Abrir();
    else if (pedido > 0 && ahora - pedido > kEsperaMaxima) {
        pedido = 0; Guardar(0); escena.NoAbrio();
        App::Notify(TR("La consola no abrió el juego. Ábrelo desde el HOME."));
    }
    Botones();
}

// La foto llena la pantalla, salvo en los temas claros: allí el texto de la cabecera es
// oscuro y no se leería encima, así que la foto queda entre las dos líneas.
bool Menu::DibujarFondo(NVGcontext* vg) {
    if (!estante::RealDe(escena.ambiente) || violet::FondoClaro()) return false;
    escena.DibujarFondo(vg, lam);
    return true;
}

void Menu::Draw(NVGcontext* vg, Theme* theme) {
    MenuBase::Draw(vg, theme);
    escena.Dibujar(vg, lam, d.portada, estante::RealDe(escena.ambiente) && !violet::FondoClaro());
    escena.DibujarApertura(vg, lam, d.portada);
}

} // namespace sphaira::ui::menu::estantemenu
