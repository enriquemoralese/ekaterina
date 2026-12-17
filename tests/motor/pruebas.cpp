#include "Afinacion.h"
#include "Motor.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace
{
std::atomic<bool> vigilarMemoria { false };
std::atomic<int> asignacionesVigiladas { 0 };
}

void* operator new (std::size_t n)
{
    if (vigilarMemoria.load())
        asignacionesVigiladas.fetch_add (1);
    if (void* p = std::malloc (n == 0 ? 1 : n))
        return p;
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

namespace
{
using namespace ekaterina;

int fallas = 0;

void comprobar (bool condicion, const std::string& descripcion)
{
    std::printf ("%s  %s\n", condicion ? "PASA " : "FALLA", descripcion.c_str());
    if (! condicion)
        ++fallas;
}

std::unique_ptr<JuegoMuestras> juegoSeno (int raiz, double hz, double fs, double segundos, double fase = 0.0,
                                         float amplitud = 0.5f, int velMin = 1, int velMax = 127)
{
    const auto largo = static_cast<int64_t> (segundos * fs);
    std::vector<float> datos (static_cast<size_t> (largo));
    for (int64_t i = 0; i < largo; ++i)
        datos[size_t (i)] = amplitud * float (std::sin (2.0 * M_PI * hz * double (i) / fs + fase));
    auto juego = std::make_unique<JuegoMuestras>();
    auto z = crearZona (datos.data(), datos.data(), largo, fs);
    z.notaRaiz = raiz;
    z.notaMin = 0;
    z.notaMax = 127;
    z.velMin = velMin;
    z.velMax = velMax;
    juego->zonas.push_back (std::move (z));
    return juego;
}

struct Toma
{
    std::vector<float> izq;
    std::vector<float> der;
};

Toma tocar (Motor& m, int muestras, const std::vector<EventoMidi>& eventos, int bloque = 256)
{
    Toma t;
    t.izq.resize (size_t (muestras));
    t.der.resize (size_t (muestras));
    std::vector<EventoMidi> enBloque;
    enBloque.reserve (eventos.size());
    size_t siguiente = 0;
    for (int inicio = 0; inicio < muestras; inicio += bloque)
    {
        const int n = std::min (bloque, muestras - inicio);
        enBloque.clear();
        while (siguiente < eventos.size() && eventos[siguiente].muestra < inicio + n)
        {
            auto e = eventos[siguiente++];
            e.muestra -= inicio;
            enBloque.push_back (e);
        }
        vigilarMemoria = true;
        m.procesar (t.izq.data() + inicio, t.der.data() + inicio, n, enBloque.data(), int (enBloque.size()));
        vigilarMemoria = false;
    }
    return t;
}

void esperarJuego (Motor& m, double fs)
{
    std::vector<float> a (64);
    std::vector<float> b (64);
    for (int i = 0; i < int (fs / 64) && m.muestrasEnUso() == nullptr; ++i)
        m.procesar (a.data(), b.data(), 64, nullptr, 0);
}

double frecuenciaMedida (const std::vector<float>& x, double fs, size_t desde, size_t hasta)
{
    double primero = -1.0;
    double ultimo = -1.0;
    int cruces = 0;
    for (size_t i = desde + 1; i < hasta; ++i)
    {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = double (i - 1) + double (-x[i - 1]) / double (x[i] - x[i - 1]);
            if (primero < 0.0)
                primero = t;
            else
                ++cruces;
            ultimo = t;
        }
    }
    return cruces > 0 ? fs * cruces / (ultimo - primero) : 0.0;
}

double cents (double medida, double esperada) { return 1200.0 * std::log2 (medida / esperada); }

float maxSegundaDiferencia (const std::vector<float>& x)
{
    float maximo = 0.0f;
    for (size_t i = 2; i < x.size(); ++i)
        maximo = std::max (maximo, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
    return maximo;
}

void pruebaCurva()
{
    comprobar (afinacion::curvaCents (60) == 0.0 && afinacion::curvaCents (72) == 0.0, "curva: igual exacto hasta C5");
    comprobar (std::abs (afinacion::curvaCents (84) - 4.0) < 1e-9, "curva: +4 cents en C6");
    comprobar (afinacion::curvaCents (96) == 8.0 && afinacion::curvaCents (108) == 8.0, "curva: tope de +8 cents desde C7");
}

void pruebaAfinacion (double fsSalida, int nota, double correccion)
{
    const double fsMuestra = 48000.0;
    auto juego = juegoSeno (69, 440.0, fsMuestra, 3.0);
    juego->zonas[0].centsCorreccion = correccion;
    Motor m;
    m.parametros.tonoHz = 20000.0f;
    m.preparar (fsSalida);
    m.publicarMuestras (juego.get());
    esperarJuego (m, fsSalida);
    const int largo = int (1.5 * fsSalida);
    auto t = tocar (m, largo, { { 0, 0x90, uint8_t (nota), 100 } });
    const double esperada = 440.0 * std::exp2 ((nota - 69 + (correccion + afinacion::curvaCents (nota)) / 100.0) / 12.0);
    const double medida = frecuenciaMedida (t.izq, fsSalida, size_t (0.2 * fsSalida), size_t (1.2 * fsSalida));
    const double error = cents (medida, esperada);
    bool finito = true;
    for (auto v : t.izq)
        finito = finito && std::isfinite (v);
    char texto[160];
    std::snprintf (texto, sizeof texto, "afinación nota %d a %.1f kHz, corrección %+.1f: error %.3f cents", nota, fsSalida / 1000.0, correccion, error);
    comprobar (finito && std::abs (error) < 0.5, texto);
}

std::unique_ptr<JuegoMuestras> juegoPrueba (double segundos = 2.0)
{
    return juegoSeno (60, 261.6256, 48000.0, segundos);
}

Motor& prepararMotor (Motor& m, const JuegoMuestras* juego)
{
    m.parametros.ataqueMs = 5.0f;
    m.parametros.liberacionS = 0.05f;
    m.preparar (48000.0);
    m.publicarMuestras (juego);
    esperarJuego (m, 48000.0);
    return m;
}

float saltoDeLaDiferencia (const JuegoMuestras* juego, std::vector<EventoMidi> base, const std::vector<EventoMidi>& extra, int muestras)
{
    Motor a;
    Motor b;
    prepararMotor (a, juego);
    prepararMotor (b, juego);
    auto conExtra = base;
    conExtra.insert (conExtra.end(), extra.begin(), extra.end());
    std::stable_sort (conExtra.begin(), conExtra.end(), [] (const EventoMidi& x, const EventoMidi& y) { return x.muestra < y.muestra; });
    auto ta = tocar (a, muestras, conExtra);
    auto tb = tocar (b, muestras, base);
    std::vector<float> diferencia (ta.izq.size());
    for (size_t i = 0; i < diferencia.size(); ++i)
        diferencia[i] = ta.izq[i] - tb.izq[i];
    return maxSegundaDiferencia (diferencia);
}

constexpr float limiteClic = 0.03f;

void comprobarSinClic (const char* escenario, const std::function<float (int)>& medir)
{
    float peor = 0.0f;
    for (int desfase = 0; desfase < 184; desfase += 23)
        peor = std::max (peor, medir (desfase));
    char texto[200];
    std::snprintf (texto, sizeof texto, "sin clic: %s (peor d2 %.4f, límite %.2f)", escenario, peor, limiteClic);
    comprobar (peor < limiteClic, texto);
}

std::vector<EventoMidi> notasSostenidas (int cuantas, int desde, int separacion)
{
    std::vector<EventoMidi> eventos;
    for (int i = 0; i < cuantas; ++i)
        eventos.push_back ({ desde + i * separacion, 0x90, uint8_t (40 + i % 48), 100 });
    return eventos;
}

void pruebaSinClics()
{
    auto juego = juegoPrueba();
    auto corto = juegoPrueba (78.25 / 261.6256);
    const int largo = 48000;

    comprobarSinClic ("inicio de nota", [&] (int d) { return saltoDeLaDiferencia (juego.get(), {}, { { 1000 + d, 0x90, 60, 100 } }, largo); });
    comprobarSinClic ("note-off", [&] (int d) { return saltoDeLaDiferencia (juego.get(), { { 0, 0x90, 60, 100 } }, { { 13000 + d, 0x80, 60, 0 } }, largo); });
    comprobarSinClic ("repetición de la misma nota", [&] (int d) { return saltoDeLaDiferencia (juego.get(), { { 0, 0x90, 60, 100 } }, { { 9000 + d, 0x90, 60, 100 } }, largo); });
    comprobarSinClic ("all-notes-off", [&] (int d) { return saltoDeLaDiferencia (juego.get(), { { 0, 0x90, 60, 100 } }, { { 9000 + d, 0xB0, 123, 0 } }, largo); });
    comprobarSinClic ("robo de voces", [&] (int d) {
        return saltoDeLaDiferencia (juego.get(), notasSostenidas (Motor::polifonia, 0, 7), { { 20000 + d, 0x90, 30, 100 } }, largo);
    });
    comprobarSinClic ("robo con todas las ranuras ocupadas", [&] (int d) {
        auto base = notasSostenidas (Motor::polifonia, 0, 7);
        auto rafaga = notasSostenidas (Motor::ranuras - Motor::polifonia, 20000, 1);
        base.insert (base.end(), rafaga.begin(), rafaga.end());
        return saltoDeLaDiferencia (juego.get(), base, { { 20100 + d, 0x90, 31, 100 } }, largo);
    });
    comprobarSinClic ("fin de la muestra", [&] (int d) {
        Motor m;
        prepararMotor (m, corto.get());
        return maxSegundaDiferencia (tocar (m, largo, { { d, 0x90, 60, 100 } }).izq);
    });

    Motor m;
    prepararMotor (m, juego.get());
    auto t = tocar (m, int (2.5 * 48000), { { 0, 0x90, 60, 100 }, { 2000, 0x80, 60, 0 } });
    bool finito = true;
    double suma = 0.0;
    for (auto v : t.izq)
    {
        finito = finito && std::isfinite (v);
        suma += v;
    }
    comprobar (finito, "salida finita");
    comprobar (std::abs (suma / double (t.izq.size())) < 1e-3, "sin DC");
    comprobar (m.vocesActivas() == 0, "todas las voces terminan");
}

void pruebaRepeticionNoAlargaLaCola()
{
    auto juego = juegoSeno (60, 261.6256, 48000.0, 20.0);
    Motor m;
    m.parametros.liberacionS = 4.0f;
    m.preparar (48000.0);
    m.publicarMuestras (juego.get());
    esperarJuego (m, 48000.0);
    tocar (m, int (1.54 * 48000), { { 0, 0x90, 60, 100 }, { 48000, 0x90, 60, 100 }, { 50400, 0x80, 60, 0 } });
    comprobar (m.vocesActivas() == 1, "la voz repetida termina en 0.12 s aunque llegue el note-off (" + std::to_string (m.vocesActivas()) + " voces)");
}

void pruebaPedalDuranteLaCarga()
{
    auto juego = juegoPrueba();
    Motor m;
    m.preparar (48000.0);
    std::vector<float> a (64);
    std::vector<float> b (64);
    EventoMidi pedal { 0, 0xB0, 64, 127 };
    m.procesar (a.data(), b.data(), 64, &pedal, 1);
    m.publicarMuestras (juego.get());
    esperarJuego (m, 48000.0);
    auto t = tocar (m, 48000, { { 0, 0x90, 60, 100 }, { 100, 0x80, 60, 0 } });
    float nivel = 0.0f;
    for (size_t i = 46000; i < 48000; ++i)
        nivel = std::max (nivel, std::abs (t.izq[i]));
    comprobar (nivel > 0.05f, "el pedal pisado antes de cargar sigue sosteniendo");
}

void pruebaCambioDeRangoDeBend()
{
    auto juego = juegoSeno (69, 440.0, 48000.0, 3.0);
    Motor m;
    m.preparar (48000.0);
    m.publicarMuestras (juego.get());
    esperarJuego (m, 48000.0);
    tocar (m, 4800, { { 0, 0x90, 69, 100 }, { 10, 0xE0, 0x7F, 0x7F } });
    m.parametros.rangoBendSemitonos = 12.0f;
    auto t = tocar (m, 48000, {});
    const double esperada = 440.0 * std::exp2 ((8191.0 / 8192.0 * 12.0) / 12.0);
    comprobar (std::abs (cents (frecuenciaMedida (t.izq, 48000.0, 4800, 40000), esperada)) < 1.0, "cambiar el rango de bend con el bend activo actualiza la altura");
}

void pruebaInterpoladorEnBordes()
{
    InterpoladorSinc interpolador;
    std::vector<float> datos (64, 1.0f);
    bool finito = true;
    for (float f : { 0.0f, 0.99999994f, 1.0f, std::nextafter (1.0f, 2.0f) })
        finito = finito && std::isfinite (interpolador.leer (datos.data(), 32, f)) && std::abs (interpolador.leer (datos.data(), 32, f) - 1.0f) < 1e-4f;
    comprobar (finito, "interpolador estable con fracción en el borde de 1.0");
}

void pruebaSinAsignaciones()
{
    const double fs = 48000.0;
    auto juego = juegoSeno (60, 261.6256, fs, 0.5);
    Motor m;
    m.preparar (fs);
    m.publicarMuestras (juego.get());
    esperarJuego (m, fs);
    std::vector<EventoMidi> eventos;
    for (int i = 0; i < 200; ++i)
    {
        eventos.push_back ({ i * 50, 0x90, uint8_t (30 + i % 60), 90 });
        eventos.push_back ({ i * 50 + 25, 0xB0, 64, uint8_t (i % 2 ? 127 : 0) });
        eventos.push_back ({ i * 50 + 30, 0xE0, uint8_t (i % 128), uint8_t (i % 128) });
        eventos.push_back ({ i * 50 + 40, 0x80, uint8_t (30 + i % 60), 0 });
    }
    for (int i = 0; i < 150; ++i)
        eventos.push_back ({ 10000 + i, 0x90, uint8_t (20 + i % 80), 100 });
    std::stable_sort (eventos.begin(), eventos.end(), [] (const EventoMidi& x, const EventoMidi& y) { return x.muestra < y.muestra; });
    asignacionesVigiladas = 0;
    tocar (m, int (fs), eventos);
    comprobar (asignacionesVigiladas.load() == 0, "cero asignaciones de memoria en el hilo de audio (" + std::to_string (asignacionesVigiladas.load()) + ")");
}

void pruebaCapasVelocidad()
{
    const double fs = 48000.0;
    auto suave = juegoSeno (60, 261.6256, fs, 1.0, 0.0, 0.2f, 1, 64);
    auto fuerte = juegoSeno (60, 261.6256, fs, 1.0, M_PI_2, 0.6f, 65, 127);
    JuegoMuestras juego;
    juego.zonas.push_back (std::move (suave->zonas[0]));
    juego.zonas.push_back (std::move (fuerte->zonas[0]));

    double anterior = 0.0;
    double saltoMaximo = 0.0;
    bool monotono = true;
    for (int vel = 1; vel <= 127; ++vel)
    {
        Motor m;
        m.parametros.dinamica = 0.0f;
        m.preparar (fs);
        m.publicarMuestras (&juego);
        esperarJuego (m, fs);
        auto t = tocar (m, 9600, { { 0, 0x90, 60, uint8_t (vel) } });
        double energia = 0.0;
        for (size_t i = 4800; i < 9600; ++i)
            energia += double (t.izq[i]) * t.izq[i];
        const double nivel = 10.0 * std::log10 (energia / 4800.0);
        if (vel > 1)
        {
            saltoMaximo = std::max (saltoMaximo, std::abs (nivel - anterior));
            monotono = monotono && nivel >= anterior - 0.01;
        }
        anterior = nivel;
    }
    char texto[160];
    std::snprintf (texto, sizeof texto, "cruce de capas de velocidad suave: salto máximo %.2f dB entre velocidades vecinas", saltoMaximo);
    comprobar (saltoMaximo < 1.0, texto);
    comprobar (monotono, "el nivel nunca baja al subir la velocidad");
}

void pruebaCambioDeJuego()
{
    const double fs = 48000.0;
    auto primero = juegoSeno (60, 261.6256, fs, 2.0);
    auto segundo = juegoSeno (60, 261.6256, fs, 2.0, 0.0, 0.3f);
    Motor m;
    m.preparar (fs);
    m.publicarMuestras (primero.get());
    esperarJuego (m, fs);
    tocar (m, 2400, { { 0, 0x90, 60, 100 } });
    m.publicarMuestras (segundo.get());
    auto t = tocar (m, 4800, {});
    comprobar (m.muestrasEnUso() == segundo.get(), "el juego nuevo entra después de silenciar las voces viejas");
    const double paso = 2.0 * M_PI * 261.6256 / fs;
    comprobar (maxSegundaDiferencia (t.izq) < float (3.0 * 0.5 * paso * paso) * 48.0f, "cambio de juego sin clic");
}
}

int main()
{
    pruebaCurva();
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int nota : { 57, 69, 70, 84, 100 })
            pruebaAfinacion (fs, nota, 0.0);
    pruebaAfinacion (48000.0, 69, 10.0);
    pruebaAfinacion (48000.0, 69, -7.5);
    pruebaInterpoladorEnBordes();
    pruebaSinClics();
    pruebaRepeticionNoAlargaLaCola();
    pruebaPedalDuranteLaCarga();
    pruebaCambioDeRangoDeBend();
    pruebaSinAsignaciones();
    pruebaCapasVelocidad();
    pruebaCambioDeJuego();
    std::printf ("\n%s: %d fallas\n", fallas == 0 ? "OK" : "FALLAS", fallas);
    return fallas == 0 ? 0 : 1;
}
