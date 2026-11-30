import json
import queue
import re
import threading
import time
import unicodedata
from datetime import datetime
import tkinter as tk
from tkinter import scrolledtext

import psutil
import requests
import serial

# ==========================================
# CONFIGURACION
# ==========================================

URL_IA = "http://localhost:11434/api/generate"
URL_SENSORES = "http://localhost:8085/data.json"

PUERTO_ARDUINO = "COM5"
BAUDIOS = 115200

modelo = "qwen2.5:1.5b"

CONTEXTO_PC = """
Eres Laui, el asistente personal de esta computadora.

PROCESADOR:
- Intel Core i5-9300H
- 4 nucleos y 8 hilos

GRAFICOS:
- NVIDIA GeForce GTX 1050
- 3 GB de VRAM
- Intel UHD Graphics 630 integrada

MEMORIA:
- 16 GB de RAM

ALMACENAMIENTO:
- SSD Patriot M.2 P300 de 256 GB

SISTEMA:
- Windows 10

INSTRUCCIONES:
- Responde siempre en español.
- Se breve, directo y natural.
- Prioriza respuestas de 1 a 3 frases.
- Evita introducciones innecesarias.
- Utiliza los sensores reales para analizar el PC.
- Nunca inventes temperaturas ni porcentajes.
- Si un sensor no esta disponible, indicalo.
"""

# ==========================================
# ESTADO Y SINCRONIZACION
# ==========================================

arduino = None
bloqueo_serial = threading.Lock()
bloqueo_sensores = threading.Lock()
cola_ui = queue.Queue()
evento_salir = threading.Event()

sensores_actuales = {}
ocupado_ia = False


def post_ui(tipo, payload=None):
    cola_ui.put((tipo, payload))


# ==========================================
# UTILIDADES
# ==========================================

def numero(valor):
    coincidencia = re.search(r"-?\d+(?:[.,]\d+)?", str(valor))
    if coincidencia:
        return float(coincidencia.group().replace(",", "."))
    return None


def formato(valor):
    if valor is None:
        return "--"
    return str(round(valor, 1))


def limpiar_texto(texto):
    texto = unicodedata.normalize("NFKD", texto)
    texto = texto.encode("ascii", "ignore").decode("ascii")
    return texto.replace("\n", " ").replace("\r", " ")


# ==========================================
# ARDUINO SERIAL
# ==========================================

def conectar_arduino():
    global arduino
    try:
        arduino = serial.Serial(
            PUERTO_ARDUINO,
            BAUDIOS,
            timeout=0.5,
            write_timeout=2
        )
        time.sleep(2)
        arduino.reset_input_buffer()
        post_ui("estado_arduino", f"Arduino: {PUERTO_ARDUINO} conectado")
        post_ui("log", "")
        return True
    except Exception as e:
        arduino = None
        post_ui("estado_arduino", f"Arduino: sin conexion ({PUERTO_ARDUINO})")
        post_ui("log", f"Error Arduino: {e}")
        return False


def enviar_arduino(mensaje):
    if arduino is None or not arduino.is_open:
        return False
    try:
        with bloqueo_serial:
            arduino.write((mensaje + "\n").encode("ascii"))
            arduino.flush()
        return True
    except Exception as e:
        post_ui("log", f"Error enviando a Arduino: {e}")
        return False


def hilo_escuchar_arduino():
    while not evento_salir.is_set():
        if arduino is None or not arduino.is_open:
            time.sleep(1)
            continue
        try:
            respuesta = arduino.readline().decode("ascii", errors="ignore").strip()
            if not respuesta:
                continue
            if respuesta == "ACK_DATA":
                pass
            elif respuesta == "NACK_DATA":
                post_ui("log", "Arduino rechazo un paquete DATA.")
            else:
                post_ui("log", f"Arduino dice: {respuesta}")
        except Exception:
            if not evento_salir.is_set():
                time.sleep(0.5)


# ==========================================
# SENSORES
# ==========================================

def obtener_sensores():
    respuesta = requests.get(URL_SENSORES, timeout=4)
    respuesta.raise_for_status()

    raiz = respuesta.json()
    datos = {}

    def recorrer(nodo):
        sensor_id = nodo.get("SensorId", "")
        nombre = nodo.get("Text", "")
        valor = nodo.get("Value", "")
        if sensor_id:
            datos[sensor_id] = {"nombre": nombre, "valor": valor}
        for hijo in nodo.get("Children", []):
            recorrer(hijo)

    recorrer(raiz)

    def leer(sensor_id):
        sensor = datos.get(sensor_id)
        if not sensor:
            return None
        return numero(sensor["valor"])

    memoria = psutil.virtual_memory()

    return {
        "CPU Intel i5-9300H": {
            "temperatura_C": leer("/intelcpu/0/temperature/0"),
            "uso_porcentaje": leer("/intelcpu/0/load/0")
        },
        "GPU NVIDIA GTX 1050": {
            "temperatura_C": leer("/gpu-nvidia/0/temperature/0"),
            "uso_porcentaje": leer("/gpu-nvidia/0/load/0"),
            "VRAM_usada_MB": leer("/gpu-nvidia/0/smalldata/1"),
            "VRAM_total_MB": leer("/gpu-nvidia/0/smalldata/2")
        },
        "GPU Intel UHD 630": {
            "uso_3D_porcentaje": next(
                (
                    numero(s["valor"])
                    for sid, s in datos.items()
                    if sid.startswith("/gpu-intel-integrated/")
                    and s["nombre"].strip() == "D3D 3D"
                ),
                None
            )
        },
        "RAM": {
            "uso_porcentaje": memoria.percent,
            "usada_GB": round(memoria.used / (1024 ** 3), 2),
            "total_GB": round(memoria.total / (1024 ** 3), 2)
        },
        "SSD Patriot M.2": {
            "temperatura_C": leer("/nvme/0/temperature/0"),
            "actividad_porcentaje": leer("/nvme/0/load/53")
        }
    }


def enviar_datos_pc(sensores):
    cpu = sensores["CPU Intel i5-9300H"]
    gpu = sensores["GPU NVIDIA GTX 1050"]
    hora = datetime.now().strftime("%H:%M")
    fecha = datetime.now().strftime("%d/%m/%Y")

    mensaje = (
        "DATA,"
        + formato(cpu["temperatura_C"]) + ","
        + formato(cpu["uso_porcentaje"]) + ","
        + formato(gpu["temperatura_C"]) + ","
        + formato(gpu["uso_porcentaje"]) + ","
        + hora + ","
        + fecha
    )
    return enviar_arduino(mensaje)


def hilo_monitor_sensores():
    global sensores_actuales
    while not evento_salir.is_set():
        try:
            sensores = obtener_sensores()
            with bloqueo_sensores:
                sensores_actuales = sensores

            enviar_datos_pc(sensores)

            cpu_t = formato(sensores["CPU Intel i5-9300H"]["temperatura_C"])
            gpu_t = formato(sensores["GPU NVIDIA GTX 1050"]["temperatura_C"])
            ram_p = formato(sensores["RAM"]["uso_porcentaje"])
            post_ui("sensores", f"CPU: {cpu_t}°C | GPU: {gpu_t}°C | RAM: {ram_p}%")
        except Exception:
            post_ui("sensores", "Sensores: esperando...")

        time.sleep(1)


# ==========================================
# CONSULTA A LA IA
# ==========================================

def hilo_preguntar_ia(pregunta):
    global ocupado_ia
    ocupado_ia = True
    post_ui("ocupado", True)

    with bloqueo_sensores:
        sensores = dict(sensores_actuales)

    contexto = (
        CONTEXTO_PC
        + "\n\nDATOS ACTUALES DE LOS SENSORES:\n"
        + json.dumps(sensores, indent=2, ensure_ascii=False)
    )

    datos = {
        "model": modelo,
        "system": contexto,
        "prompt": pregunta,
        "stream": True,
        "options": {
            "temperature": 0.6,
            "num_predict": 120
        }
    }

    post_ui("chat_prefix", "\nLaui: ")
    enviar_arduino("AI_START")

    try:
        with requests.post(URL_IA, json=datos, stream=True, timeout=180) as respuesta:
            respuesta.raise_for_status()

            for linea in respuesta.iter_lines():
                if not linea or evento_salir.is_set():
                    continue

                fragmento = json.loads(linea)
                texto = fragmento.get("response", "")

                if texto:
                    post_ui("chat_chunk", texto)
                    texto_oled = limpiar_texto(texto)
                    for caracter in texto_oled:
                        enviar_arduino("AI_TEXT," + caracter)
                        time.sleep(0.035)

        post_ui("chat_chunk", "\n")

    except Exception as e:
        post_ui("chat_chunk", f"\n[Error IA: {e}]\n")
        mensaje_error = "Error al consultar la IA."
        for caracter in mensaje_error:
            enviar_arduino("AI_TEXT," + caracter)
            time.sleep(0.035)

    finally:
        enviar_arduino("AI_END")
        ocupado_ia = False
        post_ui("ocupado", False)


# ==========================================
# INTERFAZ GRAFICA ADAPTABLE (GRID)
# ==========================================

class LauiApp:
    def __init__(self, root):
        self.root = root
        self.root.title("Laui — Asistente Local")
        self.root.geometry("540x400")
        self.root.minsize(340, 220)
        self.root.configure(bg="#12151c")

        self.root.grid_rowconfigure(0, weight=0)  # Encabezado fijo
        self.root.grid_rowconfigure(1, weight=1)  # Chat adaptable
        self.root.grid_rowconfigure(2, weight=0)  # Entrada siempre visible
        self.root.grid_rowconfigure(3, weight=0)  # Estado siempre visible
        self.root.grid_columnconfigure(0, weight=1)

        # Fila 0: Encabezado
        top = tk.Frame(root, bg="#181c26", padx=10, pady=6)
        top.grid(row=0, column=0, sticky="ew")
        top.grid_columnconfigure(0, weight=1)
        top.grid_columnconfigure(1, weight=0)

        self.lbl_titulo = tk.Label(
            top, text="LAUI", fg="#7aa2f7", bg="#181c26",
            font=("Segoe UI", 12, "bold")
        )
        self.lbl_titulo.grid(row=0, column=0, sticky="w")

        self.lbl_sensores = tk.Label(
            top, text="CPU: --°C | GPU: --°C | RAM: --%",
            fg="#a9b1d6", bg="#181c26", font=("Segoe UI", 8)
        )
        self.lbl_sensores.grid(row=0, column=1, sticky="e")

        # Fila 1: Area de chat
        self.chat = scrolledtext.ScrolledText(
            root, wrap=tk.WORD, bg="#12151c", fg="#e6edf3",
            insertbackground="#e6edf3", font=("Segoe UI", 10),
            relief=tk.FLAT, padx=10, pady=8, state=tk.DISABLED, height=6
        )
        self.chat.grid(row=1, column=0, sticky="nsew")

        # Fila 2: Barra de entrada
        bottom = tk.Frame(root, bg="#181c26", padx=8, pady=6)
        bottom.grid(row=2, column=0, sticky="ew")
        bottom.grid_columnconfigure(0, weight=1)
        bottom.grid_columnconfigure(1, weight=0)

        self.entrada = tk.Entry(
            bottom, bg="#222836", fg="#ffffff", insertbackground="#ffffff",
            font=("Segoe UI", 10), relief=tk.FLAT
        )
        self.entrada.grid(row=0, column=0, sticky="ew", ipady=5, padx=(0, 6))
        self.entrada.bind("<Return>", self.enviar_mensaje)

        self.btn_enviar = tk.Button(
            bottom, text="Enviar", bg="#3d59a1", fg="#ffffff",
            activebackground="#5677c9", activeforeground="#ffffff",
            font=("Segoe UI", 9, "bold"), relief=tk.FLAT, padx=12, pady=4,
            command=self.enviar_mensaje
        )
        self.btn_enviar.grid(row=0, column=1, sticky="e")

        # Fila 3: Barra de estado inferior
        status = tk.Frame(root, bg="#0e1117", padx=8, pady=3)
        status.grid(row=3, column=0, sticky="ew")
        status.grid_columnconfigure(0, weight=0)
        status.grid_columnconfigure(1, weight=1)

        self.lbl_arduino = tk.Label(
            status, text="Arduino: conectando...", fg="#9ece6a",
            bg="#0e1117", font=("Segoe UI", 8)
        )
        self.lbl_arduino.grid(row=0, column=0, sticky="w", padx=(0, 8))

        self.lbl_log = tk.Label(
            status, text="", fg="#737aa2",
            bg="#0e1117", font=("Segoe UI", 8), anchor="e"
        )
        self.lbl_log.grid(row=0, column=1, sticky="ew")

        self.append_chat("Laui lista. Escribe algo para comenzar.\n")

        threading.Thread(target=self.iniciar_servicios, daemon=True).start()
        self.root.after(50, self.procesar_cola)
        self.root.protocol("WM_DELETE_WINDOW", self.cerrar)

    def iniciar_servicios(self):
        conectar_arduino()
        threading.Thread(target=hilo_escuchar_arduino, daemon=True).start()
        threading.Thread(target=hilo_monitor_sensores, daemon=True).start()

    def append_chat(self, texto):
        self.chat.configure(state=tk.NORMAL)
        self.chat.insert(tk.END, texto)
        self.chat.see(tk.END)
        self.chat.configure(state=tk.DISABLED)

    def enviar_mensaje(self, event=None):
        if ocupado_ia:
            return
        pregunta = self.entrada.get().strip()
        if not pregunta:
            return
        self.entrada.delete(0, tk.END)
        self.append_chat(f"\nTú: {pregunta}")
        threading.Thread(target=hilo_preguntar_ia, args=(pregunta,), daemon=True).start()

    def procesar_cola(self):
        while not cola_ui.empty():
            try:
                tipo, payload = cola_ui.get_nowait()
            except queue.Empty:
                break

            if tipo == "sensores":
                self.lbl_sensores.config(text=payload)
            elif tipo == "estado_arduino":
                self.lbl_arduino.config(text=payload)
            elif tipo == "log":
                self.lbl_log.config(text=payload)
            elif tipo == "chat_prefix" or tipo == "chat_chunk":
                self.append_chat(payload)
            elif tipo == "ocupado":
                estado_btn = tk.DISABLED if payload else tk.NORMAL
                self.btn_enviar.config(state=estado_btn)
                self.entrada.config(state=estado_btn)
                if not payload:
                    self.entrada.focus_set()

        if not evento_salir.is_set():
            self.root.after(50, self.procesar_cola)

    def cerrar(self):
        evento_salir.set()
        if arduino is not None and arduino.is_open:
            try:
                arduino.close()
            except Exception:
                pass
        self.root.destroy()


def main():
    root = tk.Tk()
    app = LauiApp(root)
    app.entrada.focus_set()
    root.mainloop()


if __name__ == "__main__":
    main()
