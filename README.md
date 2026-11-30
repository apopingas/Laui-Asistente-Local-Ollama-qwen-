# Laui — Asistente Local con Ollama (`qwen2.5:1.5b`) y Arduino Uno

Un asistente personal local ligero pensado para funcionar con un **Arduino Uno** (ATmega328P con **32 KB de Flash** y **2 KB de SRAM**) y una pantalla **OLED SSD1306 (128×32)**, conectado por puerto serie a un script en Python con interfaz gráfica y monitoreo de hardware en Windows.

¡Siéntete libre de hacer mejoras, sugerencias o compartir tus propios cambios!

---

## ¿Qué hace este proyecto?

* **Carita animada fluida en Arduino Uno:** animaciones no bloqueantes (`millis()`) con transiciones suaves en miradas laterales, curiosidad, parpadeo, dormir/despertar, modo pensando y expresiones (`FELIZ`, `RISA`, `COMPLICIDAD`, `SEGURO`, `OOPS`, `VERGUENZA`, `SORPRESA`, `SHOCK`, `ENFADO`, `TRISTEZA`).
* **Respuestas de IA en el OLED:** recibe texto por puerto serie (`AI_START`, `AI_TEXT`, `AI_END`) desde una IA local en **Ollama** (`qwen2.5:1.5b`) y lo muestra en la pantalla OLED.
* **Sensores de PC en tiempo real:** lee datos desde un servidor JSON local (como LibreHardwareMonitor en `http://localhost:8085/data.json`) y `psutil` para dar contexto real a Laui y enviar paquetes `DATA` al Arduino.
* **Interfaz gráfica adaptable (`tkinter`):** ventana oscura redimensionable con estado de conexión, temperaturas/uso en vivo, historial de chat y barra de escritura siempre visible.
* **Arranque silencioso en Windows:** lanzador `.vbs` con `pythonw.exe` para iniciar Laui automáticamente sin mostrar consola.

---

## Requisitos

### Hardware
* **Arduino Uno** (ATmega328P: 32 KB Flash / 2 KB SRAM)
* Pantalla **OLED I2C SSD1306 de 128×32** (dirección habitual `0x3C`, `SDA` -> `A4`, `SCL` -> `A5`)
* Pulsador / botón conectado al pin `2` (con `INPUT_PULLUP`) y cable USB

### Software
* **Arduino IDE** con las librerías `Adafruit GFX Library` y `Adafruit SSD1306`
* **Python 3** con `pyserial`, `requests` y `psutil` (`tkinter` suele venir incluido en la instalación estándar de Python en Windows)
* **Ollama** corriendo en local (`http://localhost:11434`) con el modelo `qwen2.5:1.5b`
* **LibreHardwareMonitor** (o fuente compatible en `http://localhost:8085/data.json`) si deseas enviar métricas de sensores

---

## Estructura del proyecto

* `lauiGui.py` — Interfaz gráfica en `tkinter`, consulta en streaming a Ollama, lectura de sensores y comunicación serie con el Arduino.
* `lauiAI.py` — Versión por consola de Laui.
* `iniciar_laui.vbs` — Script para ejecutar `lauiGui.py` en segundo plano sin ventana de consola.
* `LauiAIArduino/` — Sketch para el Arduino Uno (`128×32` OLED, animaciones fluidas, botón y protocolo serie).

---

## Instalación y uso rápido

1. **Sube el código al Arduino Uno:** abre el sketch en `LauiAIArduino/`, selecciona **Arduino Uno** y su puerto **COM** en el Arduino IDE, y súbelo.
2. **Configura el puerto y rutas en Python:** revisa `PUERTO_ARDUINO` (por ejemplo `COM5`), `URL_IA` y `URL_SENSORES` en `lauiGui.py`.
3. **Instala dependencias de Python:**
   ```bash
   pip install pyserial requests psutil
