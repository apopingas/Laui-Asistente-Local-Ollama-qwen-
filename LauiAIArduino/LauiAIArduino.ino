#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <string.h>
#include <stdlib.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
#define BOTON 2

#define COLUMNAS 21
#define FILAS 4

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ==================================================
// DATOS DEL PC
// ==================================================

char cpuTemp[8] = "--";
char cpuLoad[8] = "--";
char gpuTemp[8] = "--";
char gpuLoad[8] = "--";
char horaPC[8] = "";
char fechaPC[12] = "";

bool datosRecibidos = false;

// ==================================================
// ESTADOS
// ==================================================

enum Estado {
  CARA,
  PARPADEO,
  EXPRESION,
  DESPERTANDO,
  DURMIENDO,
  DORMIDA,
  PENSANDO,
  TEXTO
};

Estado estado = CARA;

enum Gesto {
  FELIZ,
  RISA,
  COMPLICIDAD,
  SEGURO,
  OOPS,
  VERGUENZA,
  SORPRESA,
  SHOCK,
  ENFADO,
  TRISTEZA
};

byte gestoActual = FELIZ;

bool aiActivo = false;
bool finRecibido = false;
bool textoFinalizado = false;
bool textoVisible = false;

unsigned long ultimaActividad = 0;
unsigned long ultimoFrame = 0;
unsigned long ultimoSuave = 0;
unsigned long proximaAnimacion = 0;
unsigned long ultimoCaracter = 0;

const unsigned long tiempoDormir = 60000;
const unsigned long velocidadTexto = 25;
const unsigned long esperaRespuesta = 8000;

// ==================================================
// BOTON
// ==================================================

bool lecturaBoton = HIGH;
bool botonEstable = HIGH;

unsigned long cambioBoton = 0;

const unsigned long debounce = 50;

// ==================================================
// ANIMACIONES Y TRANSICION SUAVE
// ==================================================

const int anchoOjo = 24;
const int altoOjoBase = 18;

const int blinkFrames[] = {
  18, 15, 11, 7, 3, 2, 3, 7, 11, 15, 18
};

const int wakeFrames[] = {
  2, 5, 9, 13, 16, 18
};

const int sleepFrames[] = {
  18, 15, 11, 7, 4, 2
};

const byte blinkCantidad = 11;
const byte wakeCantidad = 6;
const byte sleepCantidad = 6;

byte frameAnimacion = 0;

// Posicion y tamano actuales (suavizados)
int actualDx = 0;
int actualDy = 0;
int actualAlto1 = altoOjoBase;
int actualAlto2 = altoOjoBase;
int actualOffsetY1 = 0;
int actualOffsetY2 = 0;

// Posicion y tamano objetivo
int objetivoDx = 0;
int objetivoDy = 0;
int objetivoAlto1 = altoOjoBase;
int objetivoAlto2 = altoOjoBase;
int objetivoOffsetY1 = 0;
int objetivoOffsetY2 = 0;

byte fasePensando = 0;
unsigned long finPausaMirada = 0;
bool esperandoPausaMirada = false;

// ==================================================
// COMUNICACION SERIAL
// ==================================================

char lineaSerial[80];
byte posicionSerial = 0;

// ==================================================
// COLA DE TEXTO
// ==================================================

char cola[64];

byte colaInicio = 0;
byte colaFinal = 0;

// ==================================================
// TEXTO MOSTRADO
// ==================================================

char lineas[FILAS][COLUMNAS + 1];

char palabra[32];

byte longitudPalabra = 0;
byte filaActual = 0;
byte columnaActual = 0;

// ==================================================
// ALERTAS
// ==================================================

bool alertaCPU = false;
bool alertaGPU = false;

// Declaracion adelantada para evitar errores del preprocesador con valores por defecto
void dibujarOjos(int alto1, int alto2, int dx = 0, int dy = 0, int offY1 = 0, int offY2 = 0);

// ==================================================
// CONFIGURACION
// ==================================================

void setup() {
  pinMode(BOTON, INPUT_PULLUP);

  lecturaBoton = digitalRead(BOTON);
  botonEstable = lecturaBoton;

  Serial.begin(115200);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    while (true) {}
  }

  display.setRotation(2);
  display.setTextColor(SSD1306_WHITE);

  randomSeed(analogRead(A0));

  limpiarTexto();

  ultimaActividad = millis();
  resetearOjosSuaves();
  programarAnimacion();
  dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
}

// ==================================================
// BUCLE PRINCIPAL
// ==================================================

void loop() {
  leerBoton();
  recibirSerial();
  actualizarTexto();
  actualizarAnimaciones();
  comprobarAlertas();

  if (!aiActivo &&
      estado != DURMIENDO &&
      estado != DORMIDA &&
      estado != DESPERTANDO &&
      millis() - ultimaActividad >= tiempoDormir) {
    comenzarDormir();
  }
}

// ==================================================
// UTILIDADES DE MOVIMIENTO SUAVE
// ==================================================

int moverHacia(int actual, int objetivo, int paso = 1) {
  if (actual < objetivo) {
    int n = actual + paso;
    return (n > objetivo) ? objetivo : n;
  }
  if (actual > objetivo) {
    int n = actual - paso;
    return (n < objetivo) ? objetivo : n;
  }
  return actual;
}

void resetearOjosSuaves() {
  actualDx = 0;
  actualDy = 0;
  actualAlto1 = altoOjoBase;
  actualAlto2 = altoOjoBase;
  actualOffsetY1 = 0;
  actualOffsetY2 = 0;

  objetivoDx = 0;
  objetivoDy = 0;
  objetivoAlto1 = altoOjoBase;
  objetivoAlto2 = altoOjoBase;
  objetivoOffsetY1 = 0;
  objetivoOffsetY2 = 0;

  esperandoPausaMirada = false;
}

bool pasoSuave(unsigned long ahora, unsigned long intervaloMs = 20) {
  if (ahora - ultimoSuave < intervaloMs) return false;
  ultimoSuave = ahora;

  int prevDx = actualDx;
  int prevDy = actualDy;
  int prevA1 = actualAlto1;
  int prevA2 = actualAlto2;
  int prevO1 = actualOffsetY1;
  int prevO2 = actualOffsetY2;

  actualDx = moverHacia(actualDx, objetivoDx, 1);
  actualDy = moverHacia(actualDy, objetivoDy, 1);
  actualAlto1 = moverHacia(actualAlto1, objetivoAlto1, 1);
  actualAlto2 = moverHacia(actualAlto2, objetivoAlto2, 1);
  actualOffsetY1 = moverHacia(actualOffsetY1, objetivoOffsetY1, 1);
  actualOffsetY2 = moverHacia(actualOffsetY2, objetivoOffsetY2, 1);

  bool cambio = (actualDx != prevDx) || (actualDy != prevDy) ||
                (actualAlto1 != prevA1) || (actualAlto2 != prevA2) ||
                (actualOffsetY1 != prevO1) || (actualOffsetY2 != prevO2);

  if (cambio) {
    dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
  }

  return cambio;
}

// ==================================================
// PROGRAMAR ANIMACION
// ==================================================

void programarAnimacion() {
  proximaAnimacion = millis() + random(1800, 3800);
}

// ==================================================
// OJOS NORMALES (CON DESPLAZAMIENTO Y CURVA SUAVE)
// ==================================================

void dibujarOjos(int alto1, int alto2, int dx, int dy, int offY1, int offY2) {
  display.clearDisplay();

  int x1 = constrain(28 + dx, 4, 42);
  int x2 = constrain(76 + dx, 62, 100);

  if (alto1 > 0) {
    int h1 = min(alto1, SCREEN_HEIGHT - 2);
    int y1 = constrain((SCREEN_HEIGHT - h1) / 2 + dy + offY1, 1, SCREEN_HEIGHT - h1 - 1);
    byte r1 = min(h1 / 2, anchoOjo / 2);

    display.fillRoundRect(x1, y1, anchoOjo, h1, r1, SSD1306_WHITE);
  }

  if (alto2 > 0) {
    int h2 = min(alto2, SCREEN_HEIGHT - 2);
    int y2 = constrain((SCREEN_HEIGHT - h2) / 2 + dy + offY2, 1, SCREEN_HEIGHT - h2 - 1);
    byte r2 = min(h2 / 2, anchoOjo / 2);

    display.fillRoundRect(x2, y2, anchoOjo, h2, r2, SSD1306_WHITE);
  }

  display.display();
}

// ==================================================
// DIBUJAR ARCO / SONRISA DE OJO
// ==================================================

void dibujarArcoOjo(int xCentro, int yBase, int ancho, int altoArco, bool haciaArriba, int grosor) {
  int mitadAncho = ancho / 2;
  int prevX = 0;
  int prevY = 0;

  for (int i = -mitadAncho; i <= mitadAncho; i++) {
    float norm = (float)i / (float)max(1, mitadAncho);
    int offsetY = (int)((1.0f - norm * norm) * altoArco);

    int x = xCentro + i;
    int y = haciaArriba ? (yBase - offsetY) : (yBase + offsetY);

    if (i > -mitadAncho) {
      for (int g = 0; g < grosor; g++) {
        display.drawLine(prevX, prevY + g, x, y + g, SSD1306_WHITE);
      }
    }

    prevX = x;
    prevY = y;
  }
}

// ==================================================
// EXPRESION FELIZ (OJOS ALEGRES CON REBOTE)
// ==================================================

void dibujarFeliz(int rebote) {
  display.clearDisplay();

  dibujarArcoOjo(40, 21 + rebote, 24, 9, true, 3);
  dibujarArcoOjo(88, 21 + rebote, 24, 9, true, 3);

  display.fillCircle(28, 21 + rebote, 1, SSD1306_WHITE);
  display.fillCircle(52, 21 + rebote, 1, SSD1306_WHITE);
  display.fillCircle(76, 21 + rebote, 1, SSD1306_WHITE);
  display.fillCircle(100, 21 + rebote, 1, SSD1306_WHITE);

  display.display();
}

// ==================================================
// DIBUJAR OJOS TRISTES
// ==================================================

void dibujarTristeza(int rebote) {
  display.clearDisplay();

  for (int g = 0; g < 3; g++) {
    display.drawLine(28, 12 + rebote + g, 52, 18 + rebote + g, SSD1306_WHITE);
    display.drawLine(76, 18 + rebote + g, 100, 12 + rebote + g, SSD1306_WHITE);
  }

  display.display();
}

// ==================================================
// DIBUJAR OJOS ENFADADOS
// ==================================================

void dibujarEnfado(int rebote) {
  display.clearDisplay();

  for (int g = 0; g < 4; g++) {
    display.drawLine(28, 11 + rebote + g, 52, 18 + rebote + g, SSD1306_WHITE);
    display.drawLine(76, 18 + rebote + g, 100, 11 + rebote + g, SSD1306_WHITE);
  }

  display.display();
}

// ==================================================
// DIBUJAR OJOS DE SORPRESA
// ==================================================

void dibujarSorpresa(int radio) {
  display.clearDisplay();

  int r = constrain(radio, 4, 12);
  display.fillCircle(40, 16, r, SSD1306_WHITE);
  display.fillCircle(88, 16, r, SSD1306_WHITE);

  display.display();
}

// ==================================================
// DIBUJAR GUIÑO
// ==================================================

void dibujarGuino(int frame) {
  display.clearDisplay();

  int altoIzq = 18;
  if (frame >= 2 && frame <= 5) {
    altoIzq = 3;
  } else if (frame == 1 || frame == 6) {
    altoIzq = 10;
  }

  int yIzq = (SCREEN_HEIGHT - altoIzq) / 2;
  display.fillRoundRect(28, yIzq, anchoOjo, altoIzq, max(1, altoIzq / 2), SSD1306_WHITE);

  dibujarArcoOjo(88, 21, 24, 8, true, 3);

  display.display();
}

// ==================================================
// DIBUJAR VERGUENZA
// ==================================================

void dibujarVerguenza(int frame) {
  display.clearDisplay();

  int alto = (frame % 2 == 0) ? 8 : 6;
  int y = (SCREEN_HEIGHT - alto) / 2 + 1;

  display.fillRoundRect(28, y, anchoOjo, alto, alto / 2, SSD1306_WHITE);
  display.fillRoundRect(76, y, anchoOjo, alto, alto / 2, SSD1306_WHITE);

  display.fillRect(22, 23, 4, 2, SSD1306_WHITE);
  display.fillRect(54, 23, 4, 2, SSD1306_WHITE);
  display.fillRect(70, 23, 4, 2, SSD1306_WHITE);
  display.fillRect(102, 23, 4, 2, SSD1306_WHITE);

  display.display();
}

// ==================================================
// DIBUJAR EXPRESIONES
// ==================================================

void dibujarGesto(byte gesto, byte frame) {
  int rebote = (frame % 4 < 2) ? 0 : 1;

  switch (gesto) {
    case FELIZ:
      dibujarFeliz(rebote);
      break;

    case RISA:
      if (frame % 3 == 0) {
        dibujarOjos(10, 10, 0, rebote, 0, 0);
      } else {
        dibujarFeliz(rebote);
      }
      break;

    case COMPLICIDAD:
      dibujarGuino(frame);
      break;

    case SEGURO:
      display.clearDisplay();
      display.fillRoundRect(28, 10, anchoOjo, 12, 6, SSD1306_WHITE);
      display.fillRoundRect(76, 10, anchoOjo, 12, 6, SSD1306_WHITE);
      display.display();
      break;

    case OOPS:
      if (frame < 3) {
        dibujarOjos(6, 6, -3, -1, 0, 0);
      } else {
        dibujarOjos(14, 14, 2, 0, 0, 0);
      }
      break;

    case VERGUENZA:
      dibujarVerguenza(frame);
      break;

    case SORPRESA:
      if (frame < 2) {
        dibujarOjos(altoOjoBase, altoOjoBase, 0, 0, 0, 0);
      } else {
        dibujarSorpresa(8 + (frame % 2) * 2);
      }
      break;

    case SHOCK:
      dibujarSorpresa((frame % 2 == 0) ? 10 : 7);
      break;

    case ENFADO:
      dibujarEnfado(rebote);
      break;

    case TRISTEZA:
      dibujarTristeza(rebote);
      break;
  }
}

// ==================================================
// INICIAR ANIMACION
// ==================================================

void iniciarAnimacion(Estado nuevoEstado) {
  estado = nuevoEstado;
  frameAnimacion = 0;
  ultimoFrame = millis();
  ultimoSuave = millis();
}

// ==================================================
// INICIAR GESTO
// ==================================================

void iniciarGesto(byte gesto) {
  gestoActual = gesto;
  iniciarAnimacion(EXPRESION);
}

// ==================================================
// ACTUALIZAR ANIMACIONES
// ==================================================

void actualizarAnimaciones() {
  unsigned long ahora = millis();

  if (estado == TEXTO) return;

  // PENSANDO (desplazamiento continuo y suave)
  if (estado == PENSANDO) {
    bool enMovimiento = pasoSuave(ahora, 22);

    if (!enMovimiento) {
      if (!esperandoPausaMirada) {
        esperandoPausaMirada = true;
        finPausaMirada = ahora + 260;
      } else if ((long)(ahora - finPausaMirada) >= 0) {
        esperandoPausaMirada = false;
        fasePensando = (fasePensando + 1) % 4;

        if (fasePensando == 0) {
          objetivoDx = -6;
          objetivoDy = -1;
          objetivoAlto1 = altoOjoBase;
          objetivoAlto2 = altoOjoBase;
          objetivoOffsetY1 = 0;
          objetivoOffsetY2 = 0;
        } else if (fasePensando == 1) {
          objetivoDx = 0;
          objetivoDy = -1;
          objetivoAlto1 = 15;
          objetivoAlto2 = altoOjoBase;
          objetivoOffsetY1 = -1;
          objetivoOffsetY2 = 0;
        } else if (fasePensando == 2) {
          objetivoDx = 6;
          objetivoDy = -1;
          objetivoAlto1 = altoOjoBase;
          objetivoAlto2 = 15;
          objetivoOffsetY1 = 0;
          objetivoOffsetY2 = -1;
        } else {
          objetivoDx = 0;
          objetivoDy = 0;
          objetivoAlto1 = altoOjoBase;
          objetivoAlto2 = altoOjoBase;
          objetivoOffsetY1 = 0;
          objetivoOffsetY2 = 0;
        }
      }
    }
    return;
  }

  // DESPERTAR
  if (estado == DESPERTANDO) {
    if (ahora - ultimoFrame < 28) return;
    ultimoFrame = ahora;

    if (frameAnimacion >= wakeCantidad) {
      estado = CARA;
      resetearOjosSuaves();
      ultimaActividad = ahora;
      dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
      programarAnimacion();
      return;
    }

    int alto = wakeFrames[frameAnimacion];
    actualAlto1 = alto;
    actualAlto2 = alto;
    dibujarOjos(alto, alto, 0, 0, 0, 0);
    frameAnimacion++;
    return;
  }

  // DORMIR
  if (estado == DURMIENDO) {
    if (ahora - ultimoFrame < 38) return;
    ultimoFrame = ahora;

    if (frameAnimacion >= sleepCantidad) {
      estado = DORMIDA;
      actualAlto1 = 2;
      actualAlto2 = 2;
      dibujarOjos(2, 2, 0, 0, 0, 0);
      return;
    }

    int alto = sleepFrames[frameAnimacion];
    actualAlto1 = alto;
    actualAlto2 = alto;
    dibujarOjos(alto, alto, 0, 0, 0, 0);
    frameAnimacion++;
    return;
  }

  // PARPADEO
  if (estado == PARPADEO) {
    if (ahora - ultimoFrame < 24) return;
    ultimoFrame = ahora;

    if (frameAnimacion >= blinkCantidad) {
      estado = CARA;
      actualAlto1 = objetivoAlto1;
      actualAlto2 = objetivoAlto2;
      dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
      programarAnimacion();
      return;
    }

    int alto = blinkFrames[frameAnimacion];
    dibujarOjos(alto, alto, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
    frameAnimacion++;
    return;
  }

  // EXPRESIONES
  if (estado == EXPRESION) {
    if (ahora - ultimoFrame < 110) return;
    ultimoFrame = ahora;

    if (frameAnimacion >= 8) {
      estado = CARA;
      resetearOjosSuaves();
      dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
      programarAnimacion();
      return;
    }

    dibujarGesto(gestoActual, frameAnimacion);
    frameAnimacion++;
    return;
  }

  // REPOSO ACTIVO (transiciones suaves + parpadeo + gestos)
  if (estado == CARA && !aiActivo) {
    bool enMovimiento = pasoSuave(ahora, 20);

    if (!enMovimiento) {
      if (esperandoPausaMirada) {
        if ((long)(ahora - finPausaMirada) >= 0) {
          esperandoPausaMirada = false;
          // Regresar suavemente al centro y tamano base
          objetivoDx = 0;
          objetivoDy = 0;
          objetivoAlto1 = altoOjoBase;
          objetivoAlto2 = altoOjoBase;
          objetivoOffsetY1 = 0;
          objetivoOffsetY2 = 0;
        }
        return;
      }

      if ((long)(ahora - proximaAnimacion) >= 0) {
        int r = random(0, 100);

        if (r < 28) {
          iniciarAnimacion(PARPADEO);
        } else if (r < 54) {
          // Mirada lateral suave con pausa y vuelta fluida
          objetivoDx = (random(0, 2) == 0) ? -7 : 7;
          objetivoDy = random(-1, 2);
          objetivoAlto1 = altoOjoBase;
          objetivoAlto2 = altoOjoBase;
          objetivoOffsetY1 = 0;
          objetivoOffsetY2 = 0;
          esperandoPausaMirada = true;
          finPausaMirada = ahora + random(650, 1250);
          ultimoSuave = ahora;
        } else if (r < 76) {
          // Mirada curiosa progresiva
          objetivoDx = random(-2, 3);
          objetivoDy = 0;
          objetivoAlto1 = altoOjoBase;
          objetivoAlto2 = 13;
          objetivoOffsetY1 = -1;
          objetivoOffsetY2 = -1;
          esperandoPausaMirada = true;
          finPausaMirada = ahora + random(600, 1100);
          ultimoSuave = ahora;
        } else {
          iniciarGesto(random(0, 10));
        }

        programarAnimacion();
      }
    }
  }
}

// ==================================================
// BOTON
// ==================================================

void leerBoton() {
  bool lectura = digitalRead(BOTON);

  if (lectura != lecturaBoton) {
    lecturaBoton = lectura;
    cambioBoton = millis();
  }

  if (millis() - cambioBoton >= debounce) {
    if (lecturaBoton != botonEstable) {
      botonEstable = lecturaBoton;

      if (botonEstable == LOW) {
        ultimaActividad = millis();

        if (!aiActivo) {
          if (estado == DORMIDA ||
              estado == DURMIENDO ||
              estado == DESPERTANDO) {
            despertar();
          } else if (estado == CARA ||
                     estado == PARPADEO ||
                     estado == EXPRESION) {
            iniciarGesto(FELIZ);
          }
        }
      }
    }
  }
}

// ==================================================
// DESPERTAR
// ==================================================

void despertar() {
  ultimaActividad = millis();
  resetearOjosSuaves();
  iniciarAnimacion(DESPERTANDO);
}

// ==================================================
// COMENZAR A DORMIR
// ==================================================

void comenzarDormir() {
  if (aiActivo) return;
  iniciarAnimacion(DURMIENDO);
}

// ==================================================
// COPIAR CAMPO
// ==================================================

void copiarCampo(char *destino, const char *origen, byte tamano) {
  strncpy(destino, origen, tamano - 1);
  destino[tamano - 1] = '\0';
}

// ==================================================
// PROCESAR DATOS DEL PC
// ==================================================

void procesarDatos(char *data) {
  char *token;

  token = strtok(data + 5, ",");
  if (token == NULL) return;
  copiarCampo(cpuTemp, token, sizeof(cpuTemp));

  token = strtok(NULL, ",");
  if (token == NULL) return;
  copiarCampo(cpuLoad, token, sizeof(cpuLoad));

  token = strtok(NULL, ",");
  if (token == NULL) return;
  copiarCampo(gpuTemp, token, sizeof(gpuTemp));

  token = strtok(NULL, ",");
  if (token == NULL) return;
  copiarCampo(gpuLoad, token, sizeof(gpuLoad));

  token = strtok(NULL, ",");
  if (token == NULL) return;
  copiarCampo(horaPC, token, sizeof(horaPC));

  token = strtok(NULL, ",");
  if (token == NULL) return;
  copiarCampo(fechaPC, token, sizeof(fechaPC));

  datosRecibidos = true;

  Serial.println(F("ACK_DATA"));
}

// ==================================================
// RECIBIR SERIAL
// ==================================================

void recibirSerial() {
  while (Serial.available() > 0) {
    char c = Serial.read();

    if (c == '\n') {
      lineaSerial[posicionSerial] = '\0';
      procesarMensaje(lineaSerial);
      posicionSerial = 0;
    } else if (c != '\r') {
      if (posicionSerial < sizeof(lineaSerial) - 1) {
        lineaSerial[posicionSerial++] = c;
      } else {
        posicionSerial = 0;
      }
    }
  }
}

// ==================================================
// PROCESAR MENSAJES
// ==================================================

void procesarMensaje(char *data) {
  if (strncmp(data, "DATA,", 5) == 0) {
    procesarDatos(data);
  } else if (strcmp(data, "AI_START") == 0) {
    iniciarIA();
  } else if (strncmp(data, "AI_TEXT,", 8) == 0) {
    if (data[8] != '\0') {
      agregarCaracter(data[8]);
    }
  } else if (strcmp(data, "AI_END") == 0) {
    finRecibido = true;
  }
}

// ==================================================
// INICIAR IA
// ==================================================

void iniciarIA() {
  if (aiActivo) return;

  aiActivo = true;
  finRecibido = false;
  textoFinalizado = false;
  textoVisible = false;

  colaInicio = 0;
  colaFinal = 0;

  limpiarTexto();

  ultimoCaracter = millis();
  resetearOjosSuaves();
  iniciarAnimacion(PENSANDO);
  dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
}

// ==================================================
// AGREGAR CARACTER
// ==================================================

void agregarCaracter(char c) {
  if (!aiActivo) {
    iniciarIA();
  }

  byte siguiente = (colaFinal + 1) % sizeof(cola);

  if (siguiente != colaInicio) {
    cola[colaFinal] = c;
    colaFinal = siguiente;
  }
}

// ==================================================
// LIMPIAR TEXTO
// ==================================================

void limpiarTexto() {
  for (byte f = 0; f < FILAS; f++) {
    lineas[f][0] = '\0';
  }

  filaActual = 0;
  columnaActual = 0;
  longitudPalabra = 0;
  palabra[0] = '\0';
}

// ==================================================
// NUEVA LINEA
// ==================================================

void nuevaLinea() {
  if (filaActual < FILAS - 1) {
    filaActual++;
  } else {
    for (byte f = 0; f < FILAS - 1; f++) {
      strcpy(lineas[f], lineas[f + 1]);
    }
    filaActual = FILAS - 1;
  }

  lineas[filaActual][0] = '\0';
  columnaActual = 0;
}

// ==================================================
// INSERTAR ESPACIO
// ==================================================

void insertarEspacio() {
  if (columnaActual > 0 && columnaActual < COLUMNAS) {
    lineas[filaActual][columnaActual] = ' ';
    columnaActual++;
    lineas[filaActual][columnaActual] = '\0';
  }
}

// ==================================================
// ESCRIBIR PALABRA
// ==================================================

void escribirPalabra() {
  if (longitudPalabra == 0) return;

  if (columnaActual > 0 &&
      columnaActual + longitudPalabra > COLUMNAS) {
    nuevaLinea();
  }

  for (byte i = 0; i < longitudPalabra; i++) {
    if (columnaActual >= COLUMNAS) {
      nuevaLinea();
    }

    lineas[filaActual][columnaActual] = palabra[i];
    columnaActual++;
    lineas[filaActual][columnaActual] = '\0';
  }

  longitudPalabra = 0;
  palabra[0] = '\0';
}

// ==================================================
// PROCESAR CARACTER
// ==================================================

void procesarCaracter(char c) {
  if (c == '\r') return;

  if (c == '\n') {
    escribirPalabra();
    nuevaLinea();
    return;
  }

  if (c == ' ' || c == '\t') {
    escribirPalabra();
    insertarEspacio();
    return;
  }

  if (longitudPalabra >= sizeof(palabra) - 1) {
    escribirPalabra();
  }

  palabra[longitudPalabra++] = c;
  palabra[longitudPalabra] = '\0';
}

// ==================================================
// ACTUALIZAR TEXTO
// ==================================================

void actualizarTexto() {
  if (!aiActivo) return;

  if (!textoVisible && colaInicio != colaFinal) {
    textoVisible = true;
    estado = TEXTO;
    dibujarIA();
  }

  if (colaInicio != colaFinal &&
      millis() - ultimoCaracter >= velocidadTexto) {
    char c = cola[colaInicio];
    colaInicio = (colaInicio + 1) % sizeof(cola);

    procesarCaracter(c);
    ultimoCaracter = millis();
    dibujarIA();
  }

  if (finRecibido &&
      colaInicio == colaFinal &&
      !textoFinalizado) {
    escribirPalabra();
    textoFinalizado = true;
    ultimoCaracter = millis();

    if (!textoVisible) {
      textoVisible = true;
      estado = TEXTO;
    }

    dibujarIA();
  }

  if (finRecibido &&
      textoFinalizado &&
      millis() - ultimoCaracter >= esperaRespuesta) {
    aiActivo = false;
    finRecibido = false;
    textoFinalizado = false;
    textoVisible = false;

    ultimaActividad = millis();
    estado = CARA;
    resetearOjosSuaves();
    dibujarOjos(actualAlto1, actualAlto2, actualDx, actualDy, actualOffsetY1, actualOffsetY2);
    programarAnimacion();
  }
}

// ==================================================
// DIBUJAR TEXTO
// ==================================================

void dibujarIA() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  for (byte f = 0; f < FILAS; f++) {
    display.setCursor(0, f * 8);
    display.print(lineas[f]);
  }

  display.display();
}

// ==================================================
// ALERTAS
// ==================================================

void comprobarAlertas() {
  float cpu = atof(cpuTemp);
  float gpu = atof(gpuTemp);

  if (!alertaCPU && cpu >= 95) {
    alertaCPU = true;
    mostrarAlerta("ALERTA CPU: 95C. Revisa refrigeracion.");
  }

  if (!alertaGPU && gpu >= 95) {
    alertaGPU = true;
    mostrarAlerta("ALERTA GPU: 95C. Revisa refrigeracion.");
  }

  if (cpu < 90) alertaCPU = false;
  if (gpu < 90) alertaGPU = false;
}

// ==================================================
// MOSTRAR ALERTA
// ==================================================

void mostrarAlerta(const char *mensaje) {
  iniciarIA();

  while (*mensaje) {
    agregarCaracter(*mensaje);
    mensaje++;
  }

  finRecibido = true;
}