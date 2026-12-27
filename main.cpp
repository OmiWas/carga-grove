// Pantalla de carga Omi Was v1.4 (GTA SA 2.10 arm64)
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <SLES/OpenSLES.h>
#include <GLES2/gl2.h>

MYMOD(com.grove.carga, OmiWasCarga, 1.4, OmiWas)

struct CRect { float left, top, right, bottom; };
struct CRGBA { uint8_t r, g, b, a; };
struct RsGlobalInicio { const char* nombre; int ancho; int alto; };
struct RwImagen { int flags, ancho, alto, prof, stride; uint8_t* pixeles; void* paleta; };
struct Sprite { void* textura; int x, y, w, h; };

static RsGlobalInicio* pantalla;
static float* porcentaje;
static void (*DrawRect)(const CRect&, const CRGBA&);
static void (*Dibujar)(void*, const CRect&, const CRGBA&);
static RwImagen* (*CrearImagen)(int, int, int);
static RwImagen* (*ReservarPixeles)(RwImagen*);
static int (*FormatoRaster)(RwImagen*, int, int*, int*, int*, int*);
static void* (*CrearRaster)(int, int, int, int);
static void* (*CopiarARaster)(void*, RwImagen*);
static void* (*CrearTextura)(void*);
static int (*BorrarImagen)(RwImagen*);

// 0 firma, 1 Grove St, 2 Vinewood, 3 marco de la barra, 4-11 circulo girando
static Sprite s[12];
static int estado = 0, variante = -1;
static volatile long ultimoDibujo = 0;
static volatile float nivel = 1.0f;
static bool dentro = false, filtrar = false;

static long Milis()
{
    timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

struct Imagen { int x, y, w, h; uint8_t* pix; unsigned int tex; };
static Imagen img[18]; // 12-17: fondos a pantalla completa
static int fondo = 0;

static bool Cargar()
{
    FILE* f = fopen("/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/carga.dat", "rb");
    if(!f) f = fopen("/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/carga.dat", "rb");
    if(!f) { logger->Error("No encuentro files/carga.dat"); return false; }
    int n = 0;
    if(fread(&n, 4, 1, f) != 1 || n != 18) { fclose(f); return false; }
    for(int i = 0; i < n; ++i)
    {
        int d[4];
        if(fread(d, 4, 4, f) != 4) { fclose(f); return false; }
        size_t bytes = (size_t)d[2] * d[3] * 4;
        img[i] = { d[0], d[1], d[2], d[3], (uint8_t*)malloc(bytes), 0 };
        if(fread(img[i].pix, 1, bytes, f) != bytes) { fclose(f); return false; }
    }
    fclose(f);
    return true;
}

// ---- Ruido de VHS ----
static SLPlayItf reproductor = nullptr;
static SLVolumeItf volumen = nullptr;

static bool CrearMusica()
{
    const char* rutas[] = {
        "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/carga_vhs.wav",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/carga_vhs.wav" };
    const char* ruta = access(rutas[0], R_OK) == 0 ? rutas[0] : rutas[1];
    if(access(ruta, R_OK) != 0) { logger->Error("No encuentro files/carga_vhs.wav"); return false; }
    static char uri[256];
    snprintf(uri, sizeof(uri), "file://%s", ruta);

    void* lib = dlopen("libOpenSLES.so", RTLD_NOW);
    if(!lib) return false;
    typedef SLresult (*Crear)(SLObjectItf*, SLuint32, const SLEngineOption*, SLuint32, const SLInterfaceID*, const SLboolean*);
    Crear crear = (Crear)dlsym(lib, "slCreateEngine");
    SLInterfaceID* idMotor = (SLInterfaceID*)dlsym(lib, "SL_IID_ENGINE");
    SLInterfaceID* idPlay = (SLInterfaceID*)dlsym(lib, "SL_IID_PLAY");
    SLInterfaceID* idSeek = (SLInterfaceID*)dlsym(lib, "SL_IID_SEEK");
    SLInterfaceID* idVol = (SLInterfaceID*)dlsym(lib, "SL_IID_VOLUME");
    if(!idVol) return false;
    if(!crear || !idMotor || !idPlay || !idSeek) return false;

    SLObjectItf motor, mezcla, jugador;
    SLEngineItf m;
    if(crear(&motor, 0, nullptr, 0, nullptr, nullptr) != SL_RESULT_SUCCESS) return false;
    if((*motor)->Realize(motor, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) return false;
    (*motor)->GetInterface(motor, *idMotor, &m);
    if((*m)->CreateOutputMix(m, &mezcla, 0, nullptr, nullptr) != SL_RESULT_SUCCESS) return false;
    (*mezcla)->Realize(mezcla, SL_BOOLEAN_FALSE);

    SLDataLocator_URI origen = { SL_DATALOCATOR_URI, (SLchar*)uri };
    SLDataFormat_MIME formato = { SL_DATAFORMAT_MIME, nullptr, SL_CONTAINERTYPE_UNSPECIFIED };
    SLDataSource fuente = { &origen, &formato };
    SLDataLocator_OutputMix salida = { SL_DATALOCATOR_OUTPUTMIX, mezcla };
    SLDataSink destino = { &salida, nullptr };
    const SLInterfaceID ids[] = { *idSeek, *idVol };
    const SLboolean req[] = { SL_BOOLEAN_TRUE, SL_BOOLEAN_TRUE };
    if((*m)->CreateAudioPlayer(m, &jugador, &fuente, &destino, 2, ids, req) != SL_RESULT_SUCCESS) return false;
    if((*jugador)->Realize(jugador, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) return false;
    SLSeekItf bucle;
    (*jugador)->GetInterface(jugador, *idSeek, &bucle);
    (*bucle)->SetLoop(bucle, SL_BOOLEAN_TRUE, 0, SL_TIME_UNKNOWN);
    (*jugador)->GetInterface(jugador, *idPlay, &reproductor);
    (*jugador)->GetInterface(jugador, *idVol, &volumen);
    return true;
}

static void* Vigilante(void*)
{
    bool sonando = false, listo = false, fallo = false;
    for(;;)
    {
        usleep(100000);
        bool cargando = ultimoDibujo != 0 && Milis() - ultimoDibujo < 2500;
        if(cargando && !listo && !fallo) { listo = CrearMusica(); fallo = !listo; }
        if(!listo) continue;
        float v = nivel;
        (*volumen)->SetVolumeLevel(volumen, v > 0.001f ? (SLmillibel)(2000.0f * log10f(v)) : SL_MILLIBEL_MIN);
        if(cargando == sonando) continue;
        sonando = cargando;
        (*reproductor)->SetPlayState(reproductor, sonando ? SL_PLAYSTATE_PLAYING : SL_PLAYSTATE_PAUSED);
    }
    return nullptr;
}

// ---- Filtro de cinta sobre TODA la pantalla ----
#define GL(f) static decltype(&f) p_##f = nullptr;
#define LISTA GL(glGetIntegerv) GL(glIsEnabled) GL(glEnable) GL(glDisable) GL(glCreateShader) GL(glShaderSource) \
    GL(glCompileShader) GL(glGetShaderiv) GL(glCreateProgram) GL(glAttachShader) GL(glBindAttribLocation) GL(glLinkProgram) \
    GL(glGetProgramiv) GL(glUseProgram) GL(glGetUniformLocation) GL(glUniform1f) GL(glUniform1i) GL(glGenTextures) \
    GL(glTexImage2D) GL(glBlendFunc) GL(glUniform4f) GL(glBindTexture) GL(glTexParameteri) GL(glActiveTexture) GL(glCopyTexImage2D) GL(glBindBuffer) GL(glBindFramebuffer) \
    GL(glVertexAttribPointer) GL(glEnableVertexAttribArray) GL(glDisableVertexAttribArray) GL(glGetVertexAttribiv) \
    GL(glGetVertexAttribPointerv) GL(glDrawArrays) GL(glViewport) GL(glColorMask) GL(glGetBooleanv)
LISTA
#undef GL
static void (*p_glBindVertexArray)(GLuint) = nullptr;

static bool CargarGL()
{
    void* lib = dlopen("libGLESv2.so", RTLD_NOW);
    if(!lib) return false;
    bool ok = true;
#define GL(f) p_##f = (decltype(&f))dlsym(lib, #f); if(!p_##f) ok = false;
    LISTA
#undef GL
    p_glBindVertexArray = (void (*)(GLuint))dlsym(lib, "glBindVertexArray");
    return ok;
}

static const char* VS =
    "attribute vec2 p; varying vec2 uv;"
    "void main(){ uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }";
static const char* FS =
    "precision mediump float; varying vec2 uv; uniform sampler2D tex; uniform float t;"
    "float azar(vec2 c){ return fract(sin(dot(c, vec2(12.9898, 78.233))) * 43758.5453); }"
    "void main(){"
    " vec2 c = uv; float fila = floor(c.y * 240.0); float q = floor(t * 18.0);"
    " c.x += (azar(vec2(fila, q)) - 0.5) * 0.0022;"             // temblor de cinta
    " float golpe = step(mod(t, 7.0), 0.22);"                    // interferencia cada 7 s
    " float tira = azar(vec2(floor(c.y * 45.0), q));"
    " c.x += golpe * (tira - 0.5) * 0.12;"
    " float d = 0.0035 + golpe * 0.008;"                          // colores separados
    " vec3 m = vec3(texture2D(tex, c + vec2(d, 0.0)).r, texture2D(tex, c).g, texture2D(tex, c - vec2(d, 0.0)).b);"
    " float gris = dot(m, vec3(0.3, 0.59, 0.11));"
    " vec3 col = mix(m, vec3(gris), 0.85);"
    " col = col * 0.93 + 0.035;"
    " col *= 0.92 + 0.08 * step(1.0, mod(gl_FragCoord.y, 4.0));"  // lineas
    " col += (azar(uv * 731.0 + q) - 0.5) * 0.10;"               // grano
    " col += golpe * step(0.72, tira) * azar(vec2(floor(uv.x * 260.0), fila)) * 0.45;"
    " vec2 v = uv - 0.5; col *= 1.0 - dot(v, v) * 0.55;"          // vineta suave
    " gl_FragColor = vec4(col, 1.0); }";

static GLuint Compilar(GLenum tipo, const char* codigo)
{
    GLuint sh = p_glCreateShader(tipo);
    p_glShaderSource(sh, 1, &codigo, nullptr);
    p_glCompileShader(sh);
    GLint ok = 0; p_glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    return ok ? sh : 0;
}

static void Filtro()
{
    static int listo = 0;
    static GLuint prog = 0, textura = 0;
    static GLint uTex, uT;
    if(listo < 0) return;
    if(listo == 0)
    {
        listo = -1;
        if(!CargarGL()) return;
        GLuint v = Compilar(GL_VERTEX_SHADER, VS), f = Compilar(GL_FRAGMENT_SHADER, FS);
        if(!v || !f) { logger->Error("No compila el filtro"); return; }
        prog = p_glCreateProgram();
        p_glAttachShader(prog, v); p_glAttachShader(prog, f);
        p_glBindAttribLocation(prog, 0, "p");
        p_glLinkProgram(prog);
        GLint ok = 0; p_glGetProgramiv(prog, GL_LINK_STATUS, &ok);
        if(!ok) return;
        uTex = p_glGetUniformLocation(prog, "tex");
        uT = p_glGetUniformLocation(prog, "t");
        p_glGenTextures(1, &textura);
        listo = 1;
    }

    // guardar el estado del juego
    GLint progAntes, activa, texAntes, bufAntes, fbo, vista[4], vao = 0;
    GLboolean mascara[4];
    p_glGetIntegerv(GL_CURRENT_PROGRAM, &progAntes);
    p_glGetIntegerv(GL_ACTIVE_TEXTURE, &activa);
    p_glActiveTexture(GL_TEXTURE0);
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &texAntes);
    if(p_glBindVertexArray) { p_glGetIntegerv(0x85B5, &vao); p_glBindVertexArray(0); }
    p_glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &bufAntes);
    p_glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    p_glGetIntegerv(GL_VIEWPORT, vista);
    p_glGetBooleanv(GL_COLOR_WRITEMASK, mascara);
    GLint aOn, aTam, aTipo, aNorm, aPaso, aBuf; void* aPtr = nullptr;
    p_glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &aOn);
    p_glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &aTam);
    p_glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_TYPE, &aTipo);
    p_glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &aNorm);
    p_glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &aPaso);
    p_glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &aBuf);
    p_glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &aPtr);
    const GLenum ajustes[] = { GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST };
    GLboolean estaba[5];
    for(int i = 0; i < 5; ++i) { estaba[i] = p_glIsEnabled(ajustes[i]); p_glDisable(ajustes[i]); }

    // copiar la pantalla ya dibujada y pintarla con el filtro
    int W = pantalla->ancho, H = pantalla->alto;
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glViewport(0, 0, W, H);
    p_glColorMask(1, 1, 1, 1);
    p_glBindTexture(GL_TEXTURE_2D, textura);
    p_glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 0, 0, W, H, 0);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    static const float cuadro[] = { -1,-1, 1,-1, -1,1, 1,1 };
    p_glUseProgram(prog);
    p_glUniform1i(uTex, 0);
    p_glUniform1f(uT, (Milis() % 70000) / 1000.0f);
    p_glBindBuffer(GL_ARRAY_BUFFER, 0);
    p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, cuadro);
    p_glEnableVertexAttribArray(0);
    p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // devolver todo como estaba
    p_glBindBuffer(GL_ARRAY_BUFFER, aBuf);
    p_glVertexAttribPointer(0, aTam, aTipo, aNorm, aPaso, aPtr);
    if(!aOn) p_glDisableVertexAttribArray(0);
    p_glBindBuffer(GL_ARRAY_BUFFER, bufAntes);
    if(p_glBindVertexArray) p_glBindVertexArray(vao);
    p_glBindTexture(GL_TEXTURE_2D, texAntes);
    p_glActiveTexture(activa);
    p_glUseProgram(progAntes);
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    p_glViewport(vista[0], vista[1], vista[2], vista[3]);
    p_glColorMask(mascara[0], mascara[1], mascara[2], mascara[3]);
    for(int i = 0; i < 5; ++i) if(estaba[i]) p_glEnable(ajustes[i]);
}

// ---- Dibujar encima de la carga con OpenGL ----
static const char* VS2 =
    "attribute vec2 p; uniform vec4 r; varying vec2 uv;"
    "void main(){ uv = p; vec2 q = mix(r.xy, r.zw, p); gl_Position = vec4(q.x * 2.0 - 1.0, 1.0 - q.y * 2.0, 0.0, 1.0); }";
static const char* FS2 =
    "precision mediump float; varying vec2 uv; uniform sampler2D tex; uniform vec4 color; uniform float usa;"
    "void main(){ gl_FragColor = usa > 0.5 ? texture2D(tex, uv) * color : color; }";
static GLuint prog2 = 0;
static GLint uR, uColor, uUsa;

static void Cuadro(float x1, float y1, float x2, float y2, GLuint tex, float gris, float alfa)
{
    float W = (float)pantalla->ancho, H = (float)pantalla->alto, e = H / 1080.0f;
    p_glUniform4f(uR, x1 * e / W, y1 * e / H, x2 * e / W, y2 * e / H);
    p_glUniform4f(uColor, gris, gris, gris, alfa);
    p_glUniform1f(uUsa, tex ? 1.0f : 0.0f);
    if(tex) p_glBindTexture(GL_TEXTURE_2D, tex);
    p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static void Imagen_(int i) { Cuadro(img[i].x, img[i].y, img[i].x + img[i].w, img[i].y + img[i].h, img[i].tex, 1, 1); }

static void Dibujos(float p, float osc)
{
    static int listo = 0;
    if(listo < 0 || !CargarGL()) return;
    GLint progAntes, activa, texAntes, bufAntes, vao = 0;
    p_glGetIntegerv(GL_CURRENT_PROGRAM, &progAntes);
    p_glGetIntegerv(GL_ACTIVE_TEXTURE, &activa);
    p_glActiveTexture(GL_TEXTURE0);
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &texAntes);
    if(p_glBindVertexArray) { p_glGetIntegerv(0x85B5, &vao); p_glBindVertexArray(0); }
    p_glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &bufAntes);
    if(listo == 0)
    {
        GLuint v = Compilar(GL_VERTEX_SHADER, VS2), f = Compilar(GL_FRAGMENT_SHADER, FS2);
        prog2 = p_glCreateProgram();
        p_glAttachShader(prog2, v); p_glAttachShader(prog2, f);
        p_glBindAttribLocation(prog2, 0, "p");
        p_glLinkProgram(prog2);
        uR = p_glGetUniformLocation(prog2, "r");
        uColor = p_glGetUniformLocation(prog2, "color");
        uUsa = p_glGetUniformLocation(prog2, "usa");
        for(int i = 0; i < 18; ++i)
        {
            p_glGenTextures(1, &img[i].tex);
            p_glBindTexture(GL_TEXTURE_2D, img[i].tex);
            p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img[i].w, img[i].h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img[i].pix);
            free(img[i].pix); img[i].pix = nullptr;
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        listo = 1;
    }
    GLboolean mezcla = p_glIsEnabled(GL_BLEND), prof = p_glIsEnabled(GL_DEPTH_TEST),
              cara = p_glIsEnabled(GL_CULL_FACE), tijera = p_glIsEnabled(GL_SCISSOR_TEST);
    p_glEnable(GL_BLEND); p_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_CULL_FACE); p_glDisable(GL_SCISSOR_TEST);
    static const float esquinas[] = { 0,0, 1,0, 0,1, 1,1 };
    p_glUseProgram(prog2);
    p_glBindBuffer(GL_ARRAY_BUFFER, 0);
    p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, esquinas);
    p_glEnableVertexAttribArray(0);

    Cuadro(0, 0, pantalla->ancho * 1080.0f / pantalla->alto, 1080, img[12 + fondo].tex, 1, 1);
    {
        // logo grande, centrado y un poco transparente
        static const float ancho[3] = { 340, 630, 720 }, alto[3] = { 265, 412, 360 };
        float tam = 1000.0f / ancho[variante];
        if(600.0f / alto[variante] < tam) tam = 600.0f / alto[variante];
        float centro = pantalla->ancho * 540.0f / pantalla->alto;
        float x = centro - ancho[variante] * tam / 2, y = 500 - alto[variante] * tam / 2;
        Cuadro(x, y, x + img[variante].w * tam, y + img[variante].h * tam, img[variante].tex, 1, 0.7f);
    }
    Cuadro(82, 940, 82 + 450 * p / 100.0f, 966, 0, 1, 1); // relleno de la barra
    Imagen_(3);
    Imagen_(4 + (int)((Milis() / 90) % 8)); // gira segun el tiempo
    if(osc > 0) Cuadro(0, 0, pantalla->ancho * 1080.0f / pantalla->alto, 1080, 0, 0, osc);

    p_glBindBuffer(GL_ARRAY_BUFFER, bufAntes);
    if(p_glBindVertexArray) p_glBindVertexArray(vao);
    p_glBindTexture(GL_TEXTURE_2D, texAntes);
    p_glActiveTexture(activa);
    p_glUseProgram(progAntes);
    if(!mezcla) p_glDisable(GL_BLEND);
    if(prof) p_glEnable(GL_DEPTH_TEST);
    if(cara) p_glEnable(GL_CULL_FACE);
    if(tijera) p_glEnable(GL_SCISSOR_TEST);
}

static float avance = 0, oscuro = 0;

static unsigned int (*Mostrar)(void*, void*);
static unsigned int HookOf_Mostrar(void* display, void* superficie)
{
    // se dibuja en TODOS los cuadros mientras dura la carga, para que no se asome la original
    long espera = avance >= 99.0f ? 300 : 2500;
    if(ultimoDibujo != 0 && Milis() - ultimoDibujo < espera) { Dibujos(avance, oscuro); Filtro(); }
    return Mostrar(display, superficie);
}

// Quita la barra original solo durante la carga
DECL_HOOKv(BarraOriginal, float x, float y, uint16_t w, uint8_t h, float prog,
           int8_t a, uint8_t b, uint8_t c, CRGBA c1, CRGBA c2)
{
    if(dentro) return;
    BarraOriginal(x, y, w, h, prog, a, b, c, c1, c2);
}

// la imagen original tambien cuenta como carga
DECL_HOOKv(ImagenOriginal)
{
    ImagenOriginal();
    if(estado == 1 && ultimoDibujo != 0 && avance < 99.0f) ultimoDibujo = Milis();
}

DECL_HOOKv(BarraDeCarga)
{
    dentro = true;
    BarraDeCarga();
    dentro = false;
    if(estado == 0) estado = Cargar() ? 1 : -1;
    if(estado != 1) return;

    // cada carga nueva cambia el dibujo de arriba
    if(variante < 0) variante = (int)(time(nullptr) % 3);
    else if(Milis() - ultimoDibujo > 5000) variante = (variante + 1) % 3;
    static bool elegido = false;
    if(!elegido || Milis() - ultimoDibujo > 5000)
    {
        fondo = elegido ? (fondo + 1) % 6 : (int)(time(nullptr) % 6);
        elegido = true;
    }
    ultimoDibujo = Milis();

    float p = *porcentaje;
    if(p < 0) p = 0;
    if(p > 100) p = 100;
    // difuminado al empezar y al terminar (imagen y ruido)
    float osc = 0;
    if(p < 12.0f) osc = 1.0f - p / 12.0f;
    else if(p > 85.0f) osc = (p - 85.0f) / 15.0f;
    nivel = 1.0f - osc;
    avance = p;
    oscuro = osc;
    filtrar = true;
}

#define BUSCAR(var, nombre) var = (decltype(+(var)))aml->GetSym(juego, nombre); \
    if(!var) { logger->Error("Falta " nombre); return; }

extern "C" void OnModLoad()
{
    logger->SetTag("OmiWasCarga");
    void* juego = aml->GetLibHandle("libGTASA.so");
    if(!juego) return;
    BUSCAR(pantalla, "RsGlobal")
    BUSCAR(porcentaje, "_ZN14CLoadingScreen15m_PercentLoadedE")
    uintptr_t carga = aml->GetSym(juego, "_ZN14CLoadingScreen16RenderLoadingBarEv");
    uintptr_t barra = aml->GetSym(juego, "_ZN9CSprite2d12DrawBarChartEffthfahh5CRGBAS0_");
    if(!carga || !barra) return;
    HOOK(BarraOriginal, barra);
    HOOK(BarraDeCarga, carga);
    uintptr_t splash = aml->GetSym(juego, "_ZN14CLoadingScreen12RenderSplashEv");
    if(splash) { HOOK(ImagenOriginal, splash); }
    void* egl = dlopen("libEGL.so", RTLD_NOW);
    void* mostrar = egl ? dlsym(egl, "eglSwapBuffers") : nullptr;
    if(mostrar) aml->Hook(mostrar, (void*)HookOf_Mostrar, (void**)&Mostrar);
    pthread_t hilo;
    pthread_create(&hilo, nullptr, Vigilante, nullptr);
    logger->Info("Carga Omi Was 1.4 cargada");
}
