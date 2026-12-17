#pragma once

#include "Envolvente.h"
#include "Filtro.h"
#include "Interpolador.h"
#include "Muestras.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string_view>

namespace ekaterina
{
struct EventoMidi
{
    int muestra = 0;
    uint8_t estado = 0;
    uint8_t dato1 = 0;
    uint8_t dato2 = 0;
};

struct RangoParametro
{
    float minimo;
    float maximo;
    float defecto;
};

struct Parametros
{
    static constexpr RangoParametro rangoVolumenDb { -48.0f, 6.0f, -6.0f };
    static constexpr RangoParametro rangoTonoHz { 300.0f, 20000.0f, 20000.0f };
    static constexpr RangoParametro rangoAtaqueMs { 0.5f, 500.0f, 1.0f };
    static constexpr RangoParametro rangoLiberacionS { 0.05f, 8.0f, 0.8f };
    static constexpr RangoParametro rangoDinamica { 0.0f, 1.0f, 0.6f };
    static constexpr RangoParametro rangoBend { 0.0f, 24.0f, 2.0f };

    std::atomic<float> volumenDb { rangoVolumenDb.defecto };
    std::atomic<float> tonoHz { rangoTonoHz.defecto };
    std::atomic<float> ataqueMs { rangoAtaqueMs.defecto };
    std::atomic<float> liberacionS { rangoLiberacionS.defecto };
    std::atomic<float> dinamica { rangoDinamica.defecto };
    std::atomic<float> rangoBendSemitonos { rangoBend.defecto };
};

struct DescripcionParametro
{
    const char* id;
    const char* nombre;
    RangoParametro rango;
    const char* unidad;
    bool logaritmico;
};

inline constexpr std::array<DescripcionParametro, 6> descripcionesParametros { {
    { "volumenDb", "Volumen", Parametros::rangoVolumenDb, "dB", false },
    { "tonoHz", "Tono", Parametros::rangoTonoHz, "Hz", true },
    { "ataqueMs", "Ataque", Parametros::rangoAtaqueMs, "ms", true },
    { "liberacionS", "Liberación", Parametros::rangoLiberacionS, "s", true },
    { "dinamica", "Dinámica", Parametros::rangoDinamica, "", false },
    { "rangoBend", "Rango de bend", Parametros::rangoBend, "st", false },
} };

inline std::atomic<float>* parametroPorId (Parametros& p, std::string_view id) noexcept
{
    if (id == "volumenDb") return &p.volumenDb;
    if (id == "tonoHz") return &p.tonoHz;
    if (id == "ataqueMs") return &p.ataqueMs;
    if (id == "liberacionS") return &p.liberacionS;
    if (id == "dinamica") return &p.dinamica;
    if (id == "rangoBend") return &p.rangoBendSemitonos;
    return nullptr;
}

class Motor
{
public:
    static constexpr int ranuras = 96;
    static constexpr int polifonia = 48;
    static constexpr int maxCandidatas = 64;
    static constexpr int bloqueInterno = 32;

    Motor();

    void preparar (double frecuencia) noexcept;
    void publicarMuestras (const JuegoMuestras* juego) noexcept { pendiente.store (juego, std::memory_order_release); }
    const JuegoMuestras* muestrasEnUso() const noexcept { return enUso.load (std::memory_order_acquire); }
    void procesar (float* izquierdo, float* derecho, int numMuestras, const EventoMidi* eventos, int numEventos) noexcept;
    void silenciarTodo() noexcept;
    int vocesActivas() const noexcept;

    Parametros parametros;

private:
    struct Lector
    {
        const Zona* zona = nullptr;
        double posicion = 0.0;
        double incremento = 1.0;
        float peso = 0.0f;
    };

    struct Voz
    {
        std::array<Lector, 2> lectores;
        Envolvente envolvente;
        FiltroPasaBajos filtroIzq;
        FiltroPasaBajos filtroDer;
        int nota = -1;
        float gananciaVelocidad = 1.0f;
        uint64_t orden = 0;
        bool teclaSuelta = false;
        bool sostenidaPorPedal = false;
        float ultimoIzq = 0.0f;
        float mezclaFiltro = 0.0f;
        float ultimoDer = 0.0f;

        bool activa() const noexcept { return envolvente.activa(); }
    };

    void manejarEvento (const EventoMidi& e) noexcept;
    void notaEncendida (int nota, int velocidad) noexcept;
    void notaApagada (int nota) noexcept;
    void pedal (bool abajo) noexcept;
    void actualizarIncrementos (Voz& v) const noexcept;
    void actualizarBend() noexcept;
    void cortarVoces() noexcept;
    Voz* buscarRanura() noexcept;
    void renderizar (float* izquierdo, float* derecho, int inicio, int numMuestras) noexcept;
    void renderizarVoz (Voz& v, float* izquierdo, float* derecho, int numMuestras) noexcept;

    InterpoladorSinc interpolador;
    std::array<Voz, ranuras> voces {};
    std::atomic<const JuegoMuestras*> pendiente { nullptr };
    std::atomic<const JuegoMuestras*> enUso { nullptr };
    const JuegoMuestras* actual = nullptr;
    bool cambiandoJuego = false;

    double fs = 48000.0;
    double bendSemitonos = 0.0;
    int valorBend = 8192;
    float rangoBendAplicado = -1.0f;
    float residuoIzq = 0.0f;
    float residuoDer = 0.0f;
    float coefResiduo = 0.995f;
    bool pedalAbajo = false;
    uint64_t contadorOrden = 0;
    float gananciaSuavizada = 0.0f;
    float corteSuavizado = 20000.0f;
    float mezclaFiltroObjetivo = 0.0f;
    float pasoMezclaFiltro = 1.0f / 256.0f;
    float coefSuavizado = 0.999f;
};
}
