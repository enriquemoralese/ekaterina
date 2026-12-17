#include "Motor.h"

#include "Afinacion.h"

#include <algorithm>
#include <cmath>

namespace ekaterina
{
namespace
{
constexpr double segundosCorteRobo = 0.006;
constexpr double segundosCorteCambio = 0.010;
constexpr double segundosRepeticion = 0.12;
constexpr double segundosFinMuestra = 0.005;

float dbAGanancia (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
}

Zona crearZona (const float* izquierdo, const float* derecho, int64_t largo, double frecuencia)
{
    Zona z;
    z.frecuencia = frecuencia;
    const auto total = static_cast<std::size_t> (largo + 2 * margenInterpolacion);
    z.izquierdo.assign (total, 0.0f);
    z.derecho.assign (total, 0.0f);
    std::copy (izquierdo, izquierdo + largo, z.izquierdo.begin() + margenInterpolacion);
    std::copy (derecho, derecho + largo, z.derecho.begin() + margenInterpolacion);
    return z;
}

Motor::Motor() = default;

void Motor::preparar (double frecuencia) noexcept
{
    fs = frecuencia;
    for (auto& v : voces)
    {
        v.envolvente = Envolvente {};
        v.envolvente.preparar (fs);
        v.filtroIzq.reiniciar();
        v.filtroDer.reiniciar();
        v.nota = -1;
    }
    coefSuavizado = float (std::exp (-1.0 / (0.02 * fs)));
    gananciaSuavizada = dbAGanancia (parametros.volumenDb.load());
    corteSuavizado = parametros.tonoHz.load();
}

int Motor::vocesActivas() const noexcept
{
    return int (std::count_if (voces.begin(), voces.end(), [] (const Voz& v) { return v.activa(); }));
}

void Motor::silenciarTodo() noexcept
{
    for (auto& v : voces)
        v.envolvente.cortar (segundosCorteCambio);
    pedalAbajo = false;
}

void Motor::procesar (float* izquierdo, float* derecho, int numMuestras, const EventoMidi* eventos, int numEventos) noexcept
{
    std::fill (izquierdo, izquierdo + numMuestras, 0.0f);
    std::fill (derecho, derecho + numMuestras, 0.0f);

    const auto* solicitado = pendiente.load (std::memory_order_acquire);
    if (solicitado != actual)
    {
        if (! cambiandoJuego)
        {
            silenciarTodo();
            cambiandoJuego = true;
        }
        if (vocesActivas() == 0)
        {
            actual = solicitado;
            cambiandoJuego = false;
            enUso.store (actual, std::memory_order_release);
        }
    }

    int posicion = 0;
    int siguienteEvento = 0;
    while (posicion < numMuestras)
    {
        while (siguienteEvento < numEventos && eventos[siguienteEvento].muestra <= posicion)
            manejarEvento (eventos[siguienteEvento++]);

        int fin = std::min (numMuestras, posicion + bloqueInterno);
        if (siguienteEvento < numEventos)
            fin = std::min (fin, std::max (posicion + 1, eventos[siguienteEvento].muestra));

        renderizar (izquierdo, derecho, posicion, fin - posicion);
        posicion = fin;
    }
    while (siguienteEvento < numEventos)
        manejarEvento (eventos[siguienteEvento++]);
}

void Motor::manejarEvento (const EventoMidi& e) noexcept
{
    const int tipo = e.estado & 0xF0;
    if (tipo == 0x90 && e.dato2 > 0)
        notaEncendida (e.dato1, e.dato2);
    else if (tipo == 0x80 || (tipo == 0x90 && e.dato2 == 0))
        notaApagada (e.dato1);
    else if (tipo == 0xB0 && e.dato1 == 64)
        pedal (e.dato2 >= 64);
    else if (tipo == 0xB0 && (e.dato1 == 120 || e.dato1 == 123))
        silenciarTodo();
    else if (tipo == 0xE0)
    {
        const int valor = (int (e.dato2) << 7) | int (e.dato1);
        bendSemitonos = (valor - 8192) / 8192.0 * parametros.rangoBendSemitonos.load();
        for (auto& v : voces)
            if (v.activa())
                actualizarIncrementos (v);
    }
}

void Motor::actualizarIncrementos (Voz& v) const noexcept
{
    for (auto& l : v.lectores)
    {
        if (l.zona == nullptr)
            continue;
        const double estiramiento = afinacion::curvaCents (v.nota) - afinacion::curvaCents (l.zona->notaRaiz);
        const double semitonos = (v.nota - l.zona->notaRaiz) + (l.zona->centsCorreccion + estiramiento) / 100.0 + bendSemitonos;
        l.incremento = std::exp2 (semitonos / 12.0) * l.zona->frecuencia / fs;
    }
}

Motor::Voz* Motor::buscarRanura() noexcept
{
    int sonando = 0;
    for (const auto& v : voces)
        if (v.activa() && ! v.envolvente.liberando())
            ++sonando;

    if (sonando >= polifonia)
    {
        Voz* victima = nullptr;
        for (auto& v : voces)
            if (v.activa() && ! v.envolvente.liberando() && (victima == nullptr || v.orden < victima->orden))
                victima = &v;
        if (victima != nullptr)
            victima->envolvente.cortar (segundosCorteRobo);
    }

    for (auto& v : voces)
        if (! v.activa())
            return &v;

    Voz* masSilenciosa = &voces[0];
    for (auto& v : voces)
        if (v.envolvente.valor() < masSilenciosa->envolvente.valor())
            masSilenciosa = &v;
    return masSilenciosa;
}

void Motor::notaEncendida (int nota, int velocidad) noexcept
{
    if (actual == nullptr || cambiandoJuego)
        return;

    std::array<const Zona*, maxCandidatas> candidatas {};
    int numCandidatas = 0;
    for (const auto& z : actual->zonas)
        if (nota >= z.notaMin && nota <= z.notaMax && numCandidatas < maxCandidatas)
            candidatas[numCandidatas++] = &z;
    if (numCandidatas == 0)
        return;

    std::sort (candidatas.begin(), candidatas.begin() + numCandidatas,
               [] (const Zona* a, const Zona* b) { return a->velCentro() < b->velCentro(); });

    const Zona* baja = candidatas[0];
    const Zona* alta = nullptr;
    float pesoAlta = 0.0f;
    if (velocidad >= candidatas[numCandidatas - 1]->velCentro())
        baja = candidatas[numCandidatas - 1];
    else
    {
        for (int i = 0; i + 1 < numCandidatas; ++i)
        {
            const double c0 = candidatas[i]->velCentro();
            const double c1 = candidatas[i + 1]->velCentro();
            if (velocidad >= c0 && velocidad < c1)
            {
                baja = candidatas[i];
                alta = candidatas[i + 1];
                const double t = (velocidad - c0) / (c1 - c0);
                pesoAlta = float (std::clamp ((t - 0.25) / 0.5, 0.0, 1.0));
                break;
            }
        }
    }

    for (auto& v : voces)
        if (v.activa() && v.nota == nota && ! v.envolvente.liberando())
            v.envolvente.liberar (segundosRepeticion);

    Voz* v = buscarRanura();
    v->nota = nota;
    v->orden = ++contadorOrden;
    v->teclaSuelta = false;
    v->sostenidaPorPedal = false;
    v->lectores[0] = { baja, 0.0, 1.0, std::cos (float (M_PI_2) * pesoAlta) };
    v->lectores[1] = { alta, 0.0, 1.0, alta != nullptr ? std::sin (float (M_PI_2) * pesoAlta) : 0.0f };
    const float vel = float (velocidad) / 127.0f;
    v->gananciaVelocidad = std::pow (vel, 2.0f * parametros.dinamica.load());
    v->filtroIzq.reiniciar();
    v->filtroDer.reiniciar();
    v->filtroIzq.configurar (corteSuavizado, fs);
    v->filtroDer.configurar (corteSuavizado, fs);
    actualizarIncrementos (*v);
    v->envolvente.iniciar (parametros.ataqueMs.load() / 1000.0);
}

void Motor::notaApagada (int nota) noexcept
{
    for (auto& v : voces)
    {
        if (! v.activa() || v.nota != nota || v.teclaSuelta)
            continue;
        v.teclaSuelta = true;
        if (pedalAbajo)
            v.sostenidaPorPedal = true;
        else
            v.envolvente.liberar (parametros.liberacionS.load());
    }
}

void Motor::pedal (bool abajo) noexcept
{
    pedalAbajo = abajo;
    if (abajo)
        return;
    for (auto& v : voces)
    {
        if (v.activa() && v.sostenidaPorPedal)
        {
            v.sostenidaPorPedal = false;
            v.envolvente.liberar (parametros.liberacionS.load());
        }
    }
}

void Motor::renderizar (float* izquierdo, float* derecho, int inicio, int numMuestras) noexcept
{
    const float corteObjetivo = parametros.tonoHz.load();
    const float coefBloque = std::pow (coefSuavizado, float (numMuestras));
    corteSuavizado = corteObjetivo + (corteSuavizado - corteObjetivo) * coefBloque;

    for (auto& v : voces)
    {
        if (! v.activa())
            continue;
        v.filtroIzq.configurar (corteSuavizado, fs);
        v.filtroDer.configurar (corteSuavizado, fs);
        renderizarVoz (v, izquierdo + inicio, derecho + inicio, numMuestras);
    }

    const float gananciaObjetivo = dbAGanancia (parametros.volumenDb.load());
    for (int i = inicio; i < inicio + numMuestras; ++i)
    {
        gananciaSuavizada = gananciaObjetivo + (gananciaSuavizada - gananciaObjetivo) * coefSuavizado;
        izquierdo[i] *= gananciaSuavizada;
        derecho[i] *= gananciaSuavizada;
    }
}

void Motor::renderizarVoz (Voz& v, float* izquierdo, float* derecho, int numMuestras) noexcept
{
    for (int i = 0; i < numMuestras; ++i)
    {
        float l = 0.0f;
        float r = 0.0f;
        bool algunaSonando = false;
        for (auto& lector : v.lectores)
        {
            if (lector.zona == nullptr)
                continue;
            const auto indice = static_cast<int64_t> (lector.posicion);
            if (indice >= lector.zona->largo() - 1)
            {
                lector.zona = nullptr;
                continue;
            }
            algunaSonando = true;
            const float fraccion = float (lector.posicion - double (indice));
            const int64_t base = indice + margenInterpolacion;
            const double restante = double (lector.zona->largo() - 1 - indice) / lector.incremento;
            const float finSuave = float (std::min (1.0, restante / (segundosFinMuestra * fs)));
            const float g = lector.peso * lector.zona->ganancia * finSuave;
            l += g * interpolador.leer (lector.zona->izquierdo.data(), base, fraccion);
            r += g * interpolador.leer (lector.zona->derecho.data(), base, fraccion);
            lector.posicion += lector.incremento;
        }
        if (! algunaSonando)
        {
            v.envolvente.cortar (0.0);
            v.envolvente.siguiente();
            return;
        }
        const float e = v.envolvente.siguiente() * v.gananciaVelocidad;
        izquierdo[i] += e * v.filtroIzq.procesar (l);
        derecho[i] += e * v.filtroDer.procesar (r);
        if (! v.envolvente.activa())
            return;
    }
}
}
