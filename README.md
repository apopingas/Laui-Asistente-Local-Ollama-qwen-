# Laui — Asistente Local con Ollama (`qwen2.5:1.5b`) y Arduino Uno

Un asistente personal local fácil de armar, pensado para correr en un **Arduino Uno** simple de **32 KB de Flash y 2 KB de RAM** con una pantallita **OLED 128×32** :)

La idea es simple: tu PC corre la IA en local con **Ollama** y lee las temperaturas/uso del sistema, mientras el Arduino Uno muestra una carita animada fluida y las respuestas en pantalla.

## Qué trae

* **Carita animada en el OLED:** parpadea, mira hacia los lados, hace gestos, piensa cuando le preguntas algo y se duerme si la dejas quieta.
* **Chat en ventana (`lauiGui.py`):** interfaz oscura sencilla para hablar con Laui y ver CPU, GPU y RAM sin tener una consola abierta.
* **Inicio automático (`iniciar_laui.vbs`):** para que arranque sola con Windows en segundo plano.

## Qué necesitas

* **Arduino Uno** + pantalla **OLED I2C SSD1306 (128×32)** + un botón en el pin `2`.
* **Arduino IDE** con las librerías `Adafruit GFX` y `Adafruit SSD1306`.
* **Python 3** (`pip install pyserial requests psutil`).
* **Ollama** en local con el modelo `qwen2.5:1.5b` (y **LibreHardwareMonitor** si quieres que lea los sensores de tu PC).

## Cómo usarlo

1. Sube el código de `LauiAIArduino/` a tu **Arduino Uno**.
2. Revisa el puerto `COM` en `lauiGui.py` (por defecto `COM5`).
3. Ejecuta `lauiGui.py` (o `iniciar_laui.vbs` para abrirlo sin consola).

## Contribuciones

Este es un proyecto personal y experimental: si lo pruebas, lo adaptas a otra pantalla o mejoras las animaciones o el código en Python, **¡puedes hacer tus mejoras y compartirlas!**
