// Pantalla de carga Grove v0.1 (GTA SA 2.10 arm64)
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <stdint.h>

MYMOD(com.grove.carga, GroveCarga, 0.1, Grove)

struct CRect { float left, top, right, bottom; };
struct CRGBA { uint8_t r, g, b, a; };
struct RsGlobalInicio { const char* nombre; int ancho; int alto; };

static void (*DrawRect)(const CRect&, const CRGBA&) = nullptr;
static RsGlobalInicio* pantalla = nullptr;
static float* porcentaje = nullptr; // 0 a 100
static bool dentroDeCarga = false;
static int cuadro = 0;

static void Caja(float x1, float y1, float x2, float y2, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    CRect c = { x1, y1, x2, y2 };
    CRGBA color = { r, g, b, a };
    DrawRect(c, color);
}

// Barra plana con dientes de sierra y glitch
static void MiBarra(float p)
{
    float W = (float)pantalla->ancho, H = (float)pantalla->alto;
    float x1 = W * 0.15f, x2 = W * 0.85f, y1 = H * 0.86f, y2 = H * 0.91f;
    float fin = x1 + (x2 - x1) * p / 100.0f;
    float b = H / 270.0f;

    // marco y fondo
    Caja(x1 - b * 2, y1 - b * 2, x2 + b * 2, y2 + b * 2, 74, 190, 70, 255);
    Caja(x1 - b, y1 - b, x2 + b, y2 + b, 5, 12, 6, 255);

    const int N = 18;
    float h = (y2 - y1) / N, diente = (y2 - y1) * 0.35f;
    for(int i = 0; i < N; ++i)
    {
        float k = (i % 6) / 5.0f;
        float mover = 0;
        if(cuadro % 9 < 2 && (i / 3 + cuadro) % 3 == 0) mover = b * 5;
        float der = fin - diente + k * diente + mover;
        if(der > x2) der = x2;
        if(der <= x1) continue;
        float ya = y1 + i * h;
        if(mover != 0) Caja(x1 + mover * 2, ya, der + mover, ya + h, 30, 200, 255, 130);
        Caja(x1, ya, der, ya + h, 74, 190, 70, 255);
    }
}

// Oscurece al empezar y justo antes de terminar
static void Difuminado(float p)
{
    float a = 0;
    if(p < 12.0f) a = 1.0f - p / 12.0f;
    else if(p > 85.0f) a = (p - 85.0f) / 15.0f;
    if(a <= 0) return;
    if(a > 1) a = 1;
    Caja(0, 0, (float)pantalla->ancho, (float)pantalla->alto, 0, 0, 0, (uint8_t)(a * 255));
}

// Oculta la barra original solo durante la carga
DECL_HOOKv(BarraOriginal, float x, float y, uint16_t w, uint8_t h, float prog,
           int8_t a, uint8_t b, uint8_t c, CRGBA c1, CRGBA c2)
{
    if(dentroDeCarga) return;
    BarraOriginal(x, y, w, h, prog, a, b, c, c1, c2);
}

DECL_HOOKv(BarraDeCarga)
{
    dentroDeCarga = true;
    BarraDeCarga();
    dentroDeCarga = false;

    float p = *porcentaje;
    if(p < 0) p = 0;
    if(p > 100) p = 100;
    ++cuadro;
    MiBarra(p);
    Difuminado(p);
}

extern "C" void OnModLoad()
{
    logger->SetTag("GroveCarga");
    void* juego = aml->GetLibHandle("libGTASA.so");
    if(!juego) return;

    DrawRect = (void (*)(const CRect&, const CRGBA&))aml->GetSym(juego, "_ZN9CSprite2d8DrawRectERK5CRectRK5CRGBA");
    pantalla = (RsGlobalInicio*)aml->GetSym(juego, "RsGlobal");
    porcentaje = (float*)aml->GetSym(juego, "_ZN14CLoadingScreen15m_PercentLoadedE");
    uintptr_t carga = aml->GetSym(juego, "_ZN14CLoadingScreen16RenderLoadingBarEv");
    uintptr_t barra = aml->GetSym(juego, "_ZN9CSprite2d12DrawBarChartEffthfahh5CRGBAS0_");
    if(!DrawRect || !pantalla || !porcentaje || !carga || !barra)
    { logger->Error("Faltan funciones"); return; }

    HOOK(BarraOriginal, barra);
    HOOK(BarraDeCarga, carga);
    logger->Info("Pantalla de carga Grove cargada");
}
