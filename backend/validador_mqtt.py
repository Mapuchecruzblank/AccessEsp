import json
import logging
import mysql.connector
from mysql.connector import Error
import paho.mqtt.client as mqtt

logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s [%(levelname)s] %(message)s'
)

# ================ CONFIGURACIÓN ================
MQTT_BROKER = "127.0.0.1"
MQTT_PORT = 1883
MQTT_USER = "backend_sql"        # Si aún no activas auth en EMQX, déjalo en ""
MQTT_PASS = "<CLAVE_MQTT>"       # Pon aquí la contraseña que creaste en EMQX

TOPIC_SOLICITUD = "laboratorio/puerta1/solicitud"
TOPIC_RESPUESTA = "laboratorio/puerta1/respuesta"
TOPIC_DASHBOARD = "laboratorio/puerta1/eventos"

DB_CONFIG = {
    "host": "127.0.0.1",
    "user": "validador_iot",
    "password": "<CLAVE_MYSQL>",
    "database": "access_esp",
    "autocommit": True
}
# ===============================================

def validar_y_registrar_uid(uid: str, dispositivo: str) -> dict:
    conn = None
    cursor = None
    respuesta = {
        "uid": uid,
        "acceso": False,
        "usuario": "Desconocido",
        "motivo": "UID no registrado"
    }

    try:
        conn = mysql.connector.connect(**DB_CONFIG)
        cursor = conn.cursor(dictionary=True)

        # 1. Buscar la tarjeta en la base de datos
        query_user = "SELECT id, nombre, rol, activo FROM usuarios_rfid WHERE uid = %s LIMIT 1"
        cursor.execute(query_user, (uid,))
        usuario = cursor.fetchone()

        usuario_id = None
        if usuario:
            usuario_id = usuario["id"]
            if usuario["activo"]:
                respuesta["acceso"] = True
                respuesta["usuario"] = f"{usuario['nombre']} ({usuario['rol']})"
                respuesta["motivo"] = "Acceso autorizado"
            else:
                respuesta["acceso"] = False
                respuesta["usuario"] = usuario["nombre"]
                respuesta["motivo"] = "Credencial revocada/inactiva"

        # 2. Registrar el intento en logs_acceso
        query_log = """
            INSERT INTO logs_acceso (uid_leido, usuario_id, dispositivo, acceso_concedido, motivo)
            VALUES (%s, %s, %s, %s, %s)
        """
        cursor.execute(query_log, (
            uid,
            usuario_id,
            dispositivo,
            respuesta["acceso"],
            respuesta["motivo"]
        ))

    except Error as e:
        logging.error(f"Error en MySQL: {e}")
        respuesta["motivo"] = "Error interno de BD"
    finally:
        if cursor:
            cursor.close()
        if conn and conn.is_connected():
            conn.close()

    return respuesta

def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        logging.info("Conectado exitosamente a EMQX Enterprise.")
        client.subscribe(TOPIC_SOLICITUD, qos=1)
        logging.info(f"Escuchando peticiones en: {TOPIC_SOLICITUD}")
    else:
        logging.error(f"Fallo al conectar a EMQX. Código: {reason_code}")

def on_message(client, userdata, msg):
    try:
        payload_str = msg.payload.decode("utf-8")
        logging.info(f"Mensaje recibido en {msg.topic}: {payload_str}")
        data = json.loads(payload_str)

        uid = str(data.get("uid", "")).strip().upper()
        dispositivo = str(data.get("dispositivo", "esp32_desconocido")).strip()

        if not uid:
            logging.warning("Trama JSON recibida sin campo 'uid'.")
            return

        resultado = validar_y_registrar_uid(uid, dispositivo)

        respuesta_json = json.dumps(resultado)
        client.publish(TOPIC_RESPUESTA, respuesta_json, qos=1)
        client.publish(TOPIC_DASHBOARD, respuesta_json, qos=0)

        logging.info(f"Respuesta enviada al ESP32: {respuesta_json}")

    except json.JSONDecodeError:
        logging.error("El payload recibido no es un JSON válido.")
    except Exception as e:
        logging.error(f"Error procesando el mensaje: {e}")

def main():
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="Backend_Validador_SQL")
    if MQTT_USER:
        client.username_pw_set(MQTT_USER, MQTT_PASS)
    client.on_connect = on_connect
    client.on_message = on_message

    logging.info("Iniciando servicio validador MQTT <-> MySQL...")
    client.connect(MQTT_BROKER, MQTT_PORT, keepalive=60)
    client.loop_forever()

if __name__ == "__main__":
    main()
