import requests
import json
import re
import psutil
import serial
import time
import threading
import unicodedata
from datetime import datetime

# ==========================================
# CONFIGURACION
# ==========================================

URL_IA = "http://localhost:11434/api/generate"
URL_SENSORES = "http://localhost:8085/data.json"

PUERTO_ARDUINO = "COM5"
BAUDIOS = 115200

modelo = "qwen2.5:1.5b"

# ==========================================
# CONTEXTO DE LA IA
# ==========================================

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
# VARIABLES COMPARTIDAS
# ==========================================

arduino = None

bloqueo_serial = threading.Lock()
bloqueo_sensores = threading.Lock()

sensores_actuales = {}

cantidad_ack = 0
ultimo_ack = None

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
# COMUNICACION CON ARDUINO
# ==========================================

def enviar_arduino(mensaje):
    if arduino is None or not arduino.is_open:
        return False

    try:
        with bloqueo_serial:
            arduino.write((mensaje + "\n").encode("ascii"))
            arduino.flush()

        return True

    except Exception as e:
        print("\n[ARDUINO] Error enviando:", e)
        return False


def escuchar_arduino():
    global cantidad_ack
    global ultimo_ack

    while arduino is not None and arduino.is_open:
        try:
            respuesta = arduino.readline().decode(
                "ascii", errors="ignore"
            ).strip()

            if not respuesta:
                continue

            if respuesta == "ACK_DATA":
                cantidad_ack += 1
                ultimo_ack = time.time()

            elif respuesta == "NACK_DATA":
                print(
                    "\n[ARDUINO] Arduino rechazo un paquete DATA."
                )

            else:
                print("\n[ARDUINO]", respuesta)

        except Exception as e:
            if arduino is not None and arduino.is_open:
                print("\n[ARDUINO] Error leyendo respuesta:", e)

            time.sleep(0.5)


# ==========================================
# LEER SENSORES
# ==========================================

def obtener_sensores():
    respuesta = requests.get(URL_SENSORES, timeout=5)
    respuesta.raise_for_status()

    raiz = respuesta.json()
    datos = {}

    def recorrer(nodo):
        sensor_id = nodo.get("SensorId", "")
        nombre = nodo.get("Text", "")
        valor = nodo.get("Value", "")

        if sensor_id:
            datos[sensor_id] = {
                "nombre": nombre,
                "valor": valor
            }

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


# ==========================================
# ENVIAR DATOS A LA OLED
# ==========================================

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


# ==========================================
# MONITOR AUTOMATICO DE SENSORES
# ==========================================

def monitor_sensores():
    global sensores_actuales

    while True:
        try:
            sensores = obtener_sensores()

            with bloqueo_sensores:
                sensores_actuales = sensores

            enviar_datos_pc(sensores)

        except Exception as e:
            print("\n[MONITOR] Error leyendo sensores:", e)

        time.sleep(1)


# ==========================================
# ENVIAR TEXTO A OLED
# ==========================================

def enviar_respuesta_oled(texto):
    texto = limpiar_texto(texto)

    enviar_arduino("AI_START")

    for caracter in texto:
        enviar_arduino("AI_TEXT," + caracter)
        time.sleep(0.035)

    enviar_arduino("AI_END")


# ==========================================
# PREGUNTAR A LA IA
# ==========================================

def preguntar_ia(pregunta):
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

    print("\nLaui: ", end="", flush=True)

    enviar_arduino("AI_START")

    try:
        with requests.post(
            URL_IA,
            json=datos,
            stream=True,
            timeout=180
        ) as respuesta:

            respuesta.raise_for_status()

            for linea in respuesta.iter_lines():
                if not linea:
                    continue

                fragmento = json.loads(linea)
                texto = fragmento.get("response", "")

                if texto:
                    print(texto, end="", flush=True)

                    texto_oled = limpiar_texto(texto)

                    for caracter in texto_oled:
                        enviar_arduino("AI_TEXT," + caracter)
                        time.sleep(0.035)

        print("\n")

    except Exception as e:
        print("\n[IA] Error:", e)

        mensaje_error = "Error al consultar la IA."

        for caracter in mensaje_error:
            enviar_arduino("AI_TEXT," + caracter)
            time.sleep(0.035)

    finally:
        enviar_arduino("AI_END")


# ==========================================
# INICIO DEL PROGRAMA
# ==========================================

def main():
    global arduino

    try:
        print("================================")
        print("          INICIANDO LAUI")
        print("================================")

        print("\nConectando Arduino...")

        arduino = serial.Serial(
            PUERTO_ARDUINO,
            BAUDIOS,
            timeout=0.5,
            write_timeout=2
        )

        # El Arduino se reinicia al abrir el puerto.
        time.sleep(2)

        # Limpiar mensajes anteriores.
        arduino.reset_input_buffer()

        hilo_arduino = threading.Thread(
            target=escuchar_arduino,
            daemon=True
        )
        hilo_arduino.start()

        hilo_sensores = threading.Thread(
            target=monitor_sensores,
            daemon=True
        )
        hilo_sensores.start()

        print("[OK] Laui lista.")
        print("Escribe 'salir' para cerrar.\n")

        while True:
            pregunta = input("\nTu: ")

            if pregunta.lower().strip() in ["salir", "exit"]:
                break

            if not pregunta.strip():
                continue

            preguntar_ia(pregunta)

    except serial.SerialException as e:
        print("\n[ARDUINO] No se pudo conectar:", e)
        print("Comprueba COM5 y cierra el Monitor Serial.")

    except KeyboardInterrupt:
        print("\nCerrando Laui...")

    finally:
        if arduino is not None and arduino.is_open:
            arduino.close()

        print("Laui finalizada.")


if __name__ == "__main__":
    main()
