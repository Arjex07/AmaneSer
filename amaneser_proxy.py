import socket
import subprocess
import os
import sys
import time
import threading
import json
import re
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

try:
    import pyautogui
except ImportError:
    pyautogui = None
    print("[!] Sin pyautogui: Estela queda desactivada (pip install pyautogui).")


def _accesibilidad_confiable(pedir_permiso=False):
    """Devuelve True si este proceso puede enviar teclas (Estela).

    Con pedir_permiso=True macOS muestra el dialogo de Accesibilidad y
    registra este binario en Ajustes > Privacidad > Accesibilidad, que es
    la unica forma de que aparezca ahi: python3 es un ejecutable Unix y el
    selector "+" solo admite paquetes .app.
    """
    if sys.platform != "darwin":
        return True
    import ctypes
    import ctypes.util
    try:
        appserv = ctypes.cdll.LoadLibrary(
            ctypes.util.find_library("ApplicationServices"))
        if not pedir_permiso:
            appserv.AXIsProcessTrusted.restype = ctypes.c_bool
            return appserv.AXIsProcessTrusted()

        cf = ctypes.cdll.LoadLibrary(ctypes.util.find_library("CoreFoundation"))
        cf.CFDictionaryCreate.restype = ctypes.c_void_p
        cf.CFDictionaryCreate.argtypes = [
            ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p),
            ctypes.POINTER(ctypes.c_void_p), ctypes.c_long,
            ctypes.c_void_p, ctypes.c_void_p]
        clave = ctypes.c_void_p.in_dll(appserv, "kAXTrustedCheckOptionPrompt")
        verdadero = ctypes.c_void_p.in_dll(cf, "kCFBooleanTrue")
        cb_claves = ctypes.c_void_p.in_dll(cf, "kCFTypeDictionaryKeyCallBacks")
        cb_valores = ctypes.c_void_p.in_dll(cf, "kCFTypeDictionaryValueCallBacks")
        opciones = cf.CFDictionaryCreate(
            None, (ctypes.c_void_p * 1)(clave), (ctypes.c_void_p * 1)(verdadero),
            1, ctypes.byref(cb_claves), ctypes.byref(cb_valores))
        appserv.AXIsProcessTrustedWithOptions.restype = ctypes.c_bool
        appserv.AXIsProcessTrustedWithOptions.argtypes = [ctypes.c_void_p]
        return appserv.AXIsProcessTrustedWithOptions(opciones)
    except Exception as e:
        print(f"[!] No se pudo consultar Accesibilidad: {e}")
        return False


def revisar_estela():
    """Avisa en el log si Estela va a funcionar de verdad."""
    if pyautogui is None:
        return
    if _accesibilidad_confiable():
        print("[Estela] Accesibilidad concedida: el control de diapositivas funciona.")
        return
    print("[!] ESTELA INACTIVA: macOS descarta las teclas sin permiso de "
          "Accesibilidad.")
    print("[!] Se ha pedido el permiso; este binario ya aparece en Ajustes > "
          "Privacidad y seguridad > Accesibilidad.")
    print(f"[!] Activa el interruptor de: {sys.executable}")
    print("[!] Despues reinicia el proxy: "
          "launchctl kickstart -k gui/$UID/com.amaneser.proxy")
    _accesibilidad_confiable(pedir_permiso=True)

try:
    import sounddevice as sd
    import soundfile as sf
    import numpy as np
except ImportError:
    sd = sf = np = None
    print("[i] Captura con micrófono del PC no disponible; la recepción de "
          "WAV desde el reloj sigue activa.")

try:
    from google.auth.transport.requests import Request
    from google.oauth2.credentials import Credentials
    from google_auth_oauthlib.flow import InstalledAppFlow
    from googleapiclient.discovery import build
    from googleapiclient.http import MediaFileUpload
except ImportError:
    Request = Credentials = InstalledAppFlow = build = MediaFileUpload = None
    print("[!] Sin Google Drive: instala google-api-python-client, "
          "google-auth-httplib2 y google-auth-oauthlib.")

# Configuracion UDP
UDP_IP = "0.0.0.0"
UDP_PORT = int(os.environ.get("AMANESER_UDP_PORT", "4321"))
FUGAZ_UPLOAD_PORT = int(os.environ.get("AMANESER_FUGAZ_PORT", "4324"))
MAX_FUGAZ_BYTES = 4 * 1024 * 1024

# ===== GOOGLE DRIVE CONFIG =====
SCOPES = ['https://www.googleapis.com/auth/drive.file']
DRIVE_FOLDER_ID = os.environ.get("AMANESER_DRIVE_FOLDER_ID", "").strip()

def get_drive_service():
    if Credentials is None:
        return None
    creds = None
    if os.path.exists('token.json'):
        creds = Credentials.from_authorized_user_file('token.json', SCOPES)
    
    if not creds or not creds.valid:
        if creds and creds.expired and creds.refresh_token:
            creds.refresh(Request())
        else:
            if not os.path.exists('credentials.json'):
                print("⚠️ No se encontró 'credentials.json'. La subida a Drive está desactivada.")
                return None
            flow = InstalledAppFlow.from_client_secrets_file('credentials.json', SCOPES)
            creds = flow.run_local_server(port=0)
        with open('token.json', 'w') as token:
            token.write(creds.to_json())
            
    return build('drive', 'v3', credentials=creds)

drive_service = get_drive_service()

# ===== AUDIO RECORDING CONFIG =====
SAMPLE_RATE = 44100
CHANNELS = 1
is_recording = False
audio_data = []

def audio_callback(indata, frames, time_info, status):
    if is_recording:
        audio_data.append(indata.copy())

def start_recording():
    global is_recording, audio_data, audio_stream
    if sd is None:
        print("[Fugaz] Audio no disponible; revisa las dependencias del proxy.")
        return
    if not is_recording:
        print("[Fugaz] Iniciando grabacion...")
        audio_data = []
        is_recording = True
        audio_stream = sd.InputStream(samplerate=SAMPLE_RATE, channels=CHANNELS, callback=audio_callback)
        audio_stream.start()

def stop_recording_and_upload():
    global is_recording, audio_stream, audio_data
    if is_recording:
        print("[Fugaz] Deteniendo grabacion...")
        is_recording = False
        audio_stream.stop()
        audio_stream.close()
        
        if len(audio_data) > 0:
            recording = np.concatenate(audio_data, axis=0)
            timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
            filename = f"nota_fugaz_{timestamp}.wav"
            
            # Guardar archivo local
            sf.write(filename, recording, SAMPLE_RATE)
            print(f"[Fugaz] Audio guardado localmente como {filename}")
            
            # Subir a Drive en un hilo separado
            threading.Thread(target=upload_to_drive, args=(filename,)).start()

def upload_to_drive(filename):
    if not drive_service:
        print(f"[Fugaz] No hay servicio de Drive configurado. Se conservará {filename} localmente.")
        return
        
    print(f"[Fugaz] Subiendo {filename} a Google Drive...")
    try:
        file_metadata = {
            'name': Path(filename).name,
        }
        if DRIVE_FOLDER_ID:
            file_metadata['parents'] = [DRIVE_FOLDER_ID]
        media = MediaFileUpload(filename, mimetype='audio/wav', resumable=True)
        file = drive_service.files().create(body=file_metadata, media_body=media, fields='id').execute()
        print(f"[Fugaz] ¡Subida exitosa! Archivo ID: {file.get('id')}")
        
        # Eliminar archivo local para ahorrar espacio
        os.remove(filename)
    except Exception as e:
        print(f"[Fugaz] Error al subir a Drive: {e}")

class FugazUploadHandler(BaseHTTPRequestHandler):
    server_version = "AmaneSerFugaz/1.0"

    def _respond(self, status, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path != "/fugaz/upload":
            self._respond(404, {"ok": False, "error": "ruta desconocida"})
            return

        try:
            content_length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            content_length = 0
        if content_length < 45 or content_length > MAX_FUGAZ_BYTES:
            self._respond(413, {"ok": False, "error": "tamano invalido"})
            return

        requested_name = self.headers.get("X-Fugaz-Filename", "")
        safe_name = re.sub(r"[^A-Za-z0-9_.-]", "_",
                           os.path.basename(requested_name))
        if not safe_name.lower().endswith(".wav"):
            safe_name = datetime.now().strftime("nota_fugaz_%Y%m%d_%H%M%S.wav")
        final_path = Path.cwd() / safe_name
        temp_path = final_path.with_suffix(final_path.suffix + ".part")

        remaining = content_length
        first_bytes = b""
        try:
            with temp_path.open("wb") as output:
                while remaining:
                    block = self.rfile.read(min(65536, remaining))
                    if not block:
                        raise ConnectionError("transferencia incompleta")
                    if len(first_bytes) < 12:
                        first_bytes += block[:12 - len(first_bytes)]
                    output.write(block)
                    remaining -= len(block)

            if (len(first_bytes) < 12 or first_bytes[:4] != b"RIFF" or
                    first_bytes[8:12] != b"WAVE"):
                raise ValueError("cabecera WAV invalida")
            temp_path.replace(final_path)
        except Exception as error:
            temp_path.unlink(missing_ok=True)
            print(f"[Fugaz] Recepcion fallida: {error}")
            self._respond(400, {"ok": False, "error": str(error)})
            return

        print(f"[Fugaz] WAV recibido del reloj: {final_path.name} "
              f"({content_length} bytes)")
        self._respond(201, {
            "ok": True,
            "file": final_path.name,
            "drive_queued": drive_service is not None,
        })
        threading.Thread(target=upload_to_drive, args=(str(final_path),),
                         daemon=True).start()

    def log_message(self, format, *args):
        return

def start_fugaz_upload_server():
    server = ThreadingHTTPServer(("0.0.0.0", FUGAZ_UPLOAD_PORT),
                                 FugazUploadHandler)
    server.daemon_threads = True
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    print(f"[*] Fugaz recibe WAV del reloj por HTTP {FUGAZ_UPLOAD_PORT}.")
    return server

# ===== ONDA CONFIG =====
def control_spotify(command):
    script = ""
    if command == "PLAY_PAUSE":
        script = 'tell application "Spotify" to playpause'
    elif command == "NEXT_TRACK":
        script = 'tell application "Spotify" to next track'
    elif command == "PREV_TRACK":
        script = 'tell application "Spotify" to previous track'
    
    if script:
        try:
            subprocess.run(["osascript", "-e", script])
            print(f"[Onda] Spotify: {command}")
        except Exception as e:
            print(f"[Onda] Error con Spotify: {e}")

def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((UDP_IP, UDP_PORT))
    fugaz_upload_server = start_fugaz_upload_server()
    revisar_estela()
    print(f"[*] AmaneSer Proxy escuchando en el puerto UDP {UDP_PORT}...")

    try:
        while True:
            data, addr = sock.recvfrom(1024)
            cmd = data.decode('utf-8').strip()

            if cmd.startswith("AMANESER_DISCOVER|"):
                drive_status = 1 if drive_service is not None else 0
                response = (f"AMANESER_PC_READY|{socket.gethostname()}|"
                            f"DRIVE={drive_status}|"
                            f"FUGAZ_HTTP={FUGAZ_UPLOAD_PORT}")
                sock.sendto(response.encode("utf-8"), addr)
            elif cmd == "PREV_SLIDE" and pyautogui:
                pyautogui.press('left')
                print("[Estela] Diapositiva Anterior")
            elif cmd == "NEXT_SLIDE" and pyautogui:
                pyautogui.press('right')
                print("[Estela] Siguiente Diapositiva")
            elif cmd == "BLACK_SCREEN" and pyautogui:
                pyautogui.press('b')
                print("[Estela] Pantalla negra alternada")
            elif cmd == "VOLUME_UP" and pyautogui:
                pyautogui.press('volumeup')
                print("[Onda] Volumen +")
            elif cmd == "VOLUME_DOWN" and pyautogui:
                pyautogui.press('volumedown')
                print("[Onda] Volumen -")
            elif cmd in ["PLAY_PAUSE", "NEXT_TRACK", "PREV_TRACK"]:
                control_spotify(cmd)
            elif cmd == "FUGAZ_RECORD_START":
                start_recording()
            elif cmd == "FUGAZ_RECORD_STOP":
                stop_recording_and_upload()
            else:
                print(f"Comando desconocido: {cmd}")
    finally:
        fugaz_upload_server.shutdown()
        fugaz_upload_server.server_close()
        sock.close()

if __name__ == "__main__":
    main()
