#include <WiFi.h>
#include <Wire.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>
#include <addons/RTDBHelper.h>

// WIFI
const char* ssid = "A54";
const char* password = "12420502";
// FIREBASE
#define API_KEY "AIzaSyDsEb_YAGcr9S9fKjzmJKuA7RdNuJtQZJg"
#define DATABASE_URL "https://huerto-unandes-default-rtdb.firebaseio.com/"
#define USER_EMAIL "josueleonardomanriquez@gmail.com"
#define USER_PASSWORD "12341234"

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

// SENSOR BH1750
#define BH1750_ADDRESS 0x23

// PINES PARA RELÉS
const int RELE_ROJO_PIN = 2;   // GPIO2 para relé del LED rojo
const int RELE_AZUL_PIN = 4;   // GPIO4 para relé del LED azul

// CONFIGURACIÓN ESPECÍFICA PARA LECHUGA - MODO PRUEBA (1 MINUTO POR FASE)
const String PLANTA_NOMBRE = "Lechuga";
const String PLANTA_DESCRIPCION = "Verdura de hoja verde - MODO PRUEBA";
const int DURACION_CICLO = 4;     // Ciclo total de 4 minutos
const int HORAS_AZUL = 1;         // 1 minuto de luz azul (crecimiento)
const int HORAS_ROJO = 1;         // 1 minuto de luz roja (desarrollo)
const int HORAS_VIOLETA = 1;      // 1 minuto de luz violeta (complemento)
const int HORAS_DESCANSO = 1;     // 1 minuto de descanso nocturno

// VARIABLES DE CONTROL
struct ControlLED {
  bool rojo = false;
  bool azul = false;
  bool automatico = true;
};

ControlLED controlLED;

// VARIABLES PARA HORARIOS
unsigned long tiempoInicio;
bool cicloIniciado = false;

void setup() {
  Serial.begin(115200);
  Serial.println("Iniciando sistema de cultivo para LECHUGA...");
  
  // CONFIGURAR PINES PARA RELÉS
  pinMode(RELE_ROJO_PIN, OUTPUT);
  pinMode(RELE_AZUL_PIN, OUTPUT);
  
  // INICIALIZAR RELÉS APAGADOS (HIGH = apagado)
  digitalWrite(RELE_ROJO_PIN, HIGH);
  digitalWrite(RELE_AZUL_PIN, HIGH);
  
  // INICIALIZAR I2C PARA BH1750
  Wire.begin(21, 22);
  iniciarSensor();
  conectarWiFi();
  configurarFirebase();
  
  tiempoInicio = millis();
  
  Serial.println("SISTEMA LISTO - CULTIVO DE LECHUGA");
  mostrarConfiguracionLechuga();
}

void loop() {
  float lux = leerSensor();
  
  if (lux >= 0) {
    mostrarDatos(lux);
    leerControlFirebase();
    controlarLEDsLechuga();
    enviarFirebase(lux);
  } else {
    Serial.println("Error leyendo sensor");
  }
  
  delay(5000);  // Lectura cada 5 segundos
}

float leerSensor() {
  Wire.beginTransmission(BH1750_ADDRESS);
  Wire.write(0x10);
  Wire.endTransmission();
  delay(120);
  
  Wire.requestFrom(BH1750_ADDRESS, 2);
  if (Wire.available() >= 2) {
    uint16_t nivel = Wire.read() << 8;
    nivel |= Wire.read();
    return nivel / 1.2;
  }
  return -1;
}

void leerControlFirebase() {
  if (!Firebase.ready()) return;
  
  // Leer modo automático/manual
  if (Firebase.RTDB.getBool(&fbdo, "/lechuga/control/automatico")) {
    controlLED.automatico = fbdo.boolData();
  }
  
  // Solo leer valores manuales si no está en automático
  if (!controlLED.automatico) {
    if (Firebase.RTDB.getBool(&fbdo, "/lechuga/control/rojo")) {
      controlLED.rojo = fbdo.boolData();
    }
    if (Firebase.RTDB.getBool(&fbdo, "/lechuga/control/azul")) {
      controlLED.azul = fbdo.boolData();
    }
  }
}

void controlarLEDsLechuga() {
  if (controlLED.automatico) {
    unsigned long tiempoActual = (millis() - tiempoInicio) / 1000; // segundos
    unsigned long cicloCompleto = DURACION_CICLO * 60; // 4 minutos en segundos
    unsigned long segundoEnCiclo = tiempoActual % cicloCompleto;
    
    // Calcular los puntos de cambio de fase (en segundos)
    unsigned long finAzul = HORAS_AZUL * 60;                    // 0-1min: Azul
    unsigned long finRojo = finAzul + (HORAS_ROJO * 60);        // 1-2min: Rojo  
    unsigned long finVioleta = finRojo + (HORAS_VIOLETA * 60);  // 2-3min: Violeta
    // 3-4min: Descanso (resto del ciclo)
    
    if (segundoEnCiclo < finAzul) {
      // FASE 1: LUZ AZUL (0-1 minuto)
      // Estimula el crecimiento vegetativo y desarrollo de hojas
      controlLED.rojo = false;
      controlLED.azul = true;
    }
    else if (segundoEnCiclo < finRojo) {
      // FASE 2: LUZ ROJA (1-2 minutos)  
      // Ayuda al desarrollo general y fortalecimiento
      controlLED.rojo = true;
      controlLED.azul = false;
    }
    else if (segundoEnCiclo < finVioleta) {
      // FASE 3: LUZ VIOLETA (2-3 minutos)
      // Complemento nutricional y calidad de hojas
      controlLED.rojo = true;   // Rojo + Azul = Violeta
      controlLED.azul = true;
    }
    else {
      // FASE 4: DESCANSO (3-4 minutos)
      // Período de descanso para procesos metabólicos
      controlLED.rojo = false;
      controlLED.azul = false;
    }
  }
  
  // APLICAR LOS ESTADOS A LOS RELÉS (LOW = activo, HIGH = inactivo)
  digitalWrite(RELE_ROJO_PIN, controlLED.rojo ? LOW : HIGH);
  digitalWrite(RELE_AZUL_PIN, controlLED.azul ? LOW : HIGH);
}

void enviarFirebase(float lux) {
  if (!Firebase.ready()) return;
  
  // DATOS DEL SENSOR (solo informativos)
  Firebase.RTDB.setFloat(&fbdo, "/lechuga/sensor/lux", lux);
  Firebase.RTDB.setString(&fbdo, "/lechuga/sensor/estado_luz", obtenerEstadoLuz(lux));
  
  // INFORMACIÓN DE LA PLANTA
  Firebase.RTDB.setString(&fbdo, "/lechuga/planta/nombre", PLANTA_NOMBRE);
  Firebase.RTDB.setString(&fbdo, "/lechuga/planta/descripcion", PLANTA_DESCRIPCION);
  Firebase.RTDB.setInt(&fbdo, "/lechuga/planta/duracion_ciclo", DURACION_CICLO);
  Firebase.RTDB.setInt(&fbdo, "/lechuga/planta/horas_azul", HORAS_AZUL);
  Firebase.RTDB.setInt(&fbdo, "/lechuga/planta/horas_rojo", HORAS_ROJO);
  Firebase.RTDB.setInt(&fbdo, "/lechuga/planta/horas_violeta", HORAS_VIOLETA);
  Firebase.RTDB.setInt(&fbdo, "/lechuga/planta/horas_descanso", HORAS_DESCANSO);
  
  // ESTADO ACTUAL DE LOS LEDs
  Firebase.RTDB.setBool(&fbdo, "/lechuga/leds/rojo_actual", controlLED.rojo);
  Firebase.RTDB.setBool(&fbdo, "/lechuga/leds/azul_actual", controlLED.azul);
  Firebase.RTDB.setBool(&fbdo, "/lechuga/leds/modo_automatico", controlLED.automatico);
  
  // Determinar color actual
  String colorActual = "Apagado";
  if (controlLED.rojo && controlLED.azul) {
    colorActual = "Violeta";
  } else if (controlLED.rojo && !controlLED.azul) {
    colorActual = "Rojo";
  } else if (!controlLED.rojo && controlLED.azul) {
    colorActual = "Azul";
  }
  Firebase.RTDB.setString(&fbdo, "/lechuga/leds/color_actual", colorActual);
  
  // INFORMACIÓN DEL CICLO ACTUAL
  if (controlLED.automatico) {
    unsigned long tiempoActual = (millis() - tiempoInicio) / 1000;
    unsigned long cicloCompleto = DURACION_CICLO * 60; // minutos a segundos
    unsigned long segundoEnCiclo = tiempoActual % cicloCompleto;
    
    String faseActual = obtenerFaseActual(segundoEnCiclo);
    int minutoEnCiclo = segundoEnCiclo / 60;
    int segundoEnMinuto = segundoEnCiclo % 60;
    
    Firebase.RTDB.setString(&fbdo, "/lechuga/ciclo/fase_actual", faseActual);
    Firebase.RTDB.setInt(&fbdo, "/lechuga/ciclo/minuto", minutoEnCiclo);
    Firebase.RTDB.setInt(&fbdo, "/lechuga/ciclo/segundo", segundoEnMinuto);
    
    // Progreso del ciclo en porcentaje
    float progresoCiclo = (float(segundoEnCiclo) / float(cicloCompleto)) * 100.0;
    Firebase.RTDB.setFloat(&fbdo, "/lechuga/ciclo/progreso", progresoCiclo);
    
    // Tiempo restante para próximo cambio
    String proximoCambio = calcularProximoCambio(segundoEnCiclo);
    Firebase.RTDB.setString(&fbdo, "/lechuga/ciclo/proximo_cambio", proximoCambio);
  }
}

String obtenerFaseActual(unsigned long segundoEnCiclo) {
  unsigned long finAzul = HORAS_AZUL * 60;        // 60 segundos
  unsigned long finRojo = finAzul + (HORAS_ROJO * 60);     // 120 segundos
  unsigned long finVioleta = finRojo + (HORAS_VIOLETA * 60); // 180 segundos
  
  if (segundoEnCiclo < finAzul) {
    return "Azul - Crecimiento vegetativo (400-500nm)";
  }
  else if (segundoEnCiclo < finRojo) {
    return "Rojo - Desarrollo general (660-700nm)";
  }
  else if (segundoEnCiclo < finVioleta) {
    return "Violeta - Complemento nutritivo (380-450nm)";
  }
  else {
    return "Descanso - Procesos metabólicos";
  }
}

String calcularProximoCambio(unsigned long segundoEnCiclo) {
  unsigned long finAzul = HORAS_AZUL * 60;       // 60 segundos
  unsigned long finRojo = finAzul + (HORAS_ROJO * 60);    // 120 segundos
  unsigned long finVioleta = finRojo + (HORAS_VIOLETA * 60); // 180 segundos
  unsigned long finCiclo = DURACION_CICLO * 60;   // 240 segundos
  
  unsigned long proximoEvento;
  String evento;
  
  if (segundoEnCiclo < finAzul) {
    proximoEvento = finAzul;
    evento = "Cambio a Rojo";
  }
  else if (segundoEnCiclo < finRojo) {
    proximoEvento = finRojo;
    evento = "Cambio a Violeta";
  }
  else if (segundoEnCiclo < finVioleta) {
    proximoEvento = finVioleta;
    evento = "Inicio Descanso";
  }
  else {
    proximoEvento = finCiclo;
    evento = "Nuevo Ciclo (Azul)";
  }
  
  unsigned long segundosRestantes = proximoEvento - segundoEnCiclo;
  
  return evento + " en " + String(segundosRestantes) + " segundos";
}

String obtenerEstadoLuz(float lux) {
  if (lux < 5000) return "Muy Baja";
  else if (lux < 10000) return "Baja";
  else if (lux < 15000) return "Insuficiente";
  else if (lux < 25000) return "Adecuada";
  else if (lux < 35000) return "Óptima";
  else if (lux < 40000) return "Alta";
  else return "Excesiva";
}

void mostrarDatos(float lux) {
  Serial.println("=== SISTEMA CULTIVO DE LECHUGA ===");
  Serial.print("Luz ambiente: ");
  Serial.print(lux, 0);
  Serial.print(" lux - ");
  Serial.println(obtenerEstadoLuz(lux));
  
  Serial.println("--- ESTADO ACTUAL ---");
  Serial.print("Modo: ");
  Serial.println(controlLED.automatico ? "AUTOMÁTICO" : "MANUAL");
  Serial.print("LED Rojo (660-700nm): ");
  Serial.println(controlLED.rojo ? "ON" : "OFF");
  Serial.print("LED Azul (400-500nm): ");
  Serial.println(controlLED.azul ? "ON" : "OFF");
  
  // Mostrar color resultante
  if (controlLED.rojo && controlLED.azul) {
    Serial.println(">>> COLOR: VIOLETA - Complemento nutritivo");
  } else if (controlLED.rojo && !controlLED.azul) {
    Serial.println(">>> COLOR: ROJO - Desarrollo general");
  } else if (!controlLED.rojo && controlLED.azul) {
    Serial.println(">>> COLOR: AZUL - Crecimiento vegetativo");
  } else {
    Serial.println(">>> COLOR: APAGADO - Descanso metabólico");
  }
  
  if (controlLED.automatico) {
    unsigned long tiempoActual = (millis() - tiempoInicio) / 1000;
    unsigned long cicloCompleto = DURACION_CICLO * 60; // minutos a segundos
    unsigned long segundoEnCiclo = tiempoActual % cicloCompleto;
    int minutoEnCiclo = segundoEnCiclo / 60;
    int segundoEnMinuto = segundoEnCiclo % 60;
    
    Serial.print("Tiempo en ciclo: ");
    Serial.print(minutoEnCiclo);
    Serial.print(":");
    if (segundoEnMinuto < 10) Serial.print("0");
    Serial.print(segundoEnMinuto);
    Serial.print(" / ");
    Serial.print(DURACION_CICLO);
    Serial.println("min");
    
    Serial.print("Fase: ");
    Serial.println(obtenerFaseActual(segundoEnCiclo));
    
    Serial.print("Próximo cambio: ");
    Serial.println(calcularProximoCambio(segundoEnCiclo));
    
    float progreso = (float(segundoEnCiclo) / float(cicloCompleto)) * 100.0;
    Serial.print("Progreso: ");
    Serial.print(progreso, 1);
    Serial.println("%");
  }
  
  Serial.println("==================================");
}

void mostrarConfiguracionLechuga() {
  Serial.println("\n=== CONFIGURACIÓN PARA LECHUGA - MODO PRUEBA ===");
  Serial.println("Planta: " + PLANTA_NOMBRE);
  Serial.println("Descripción: " + PLANTA_DESCRIPCION);
  Serial.print("Ciclo total: ");
  Serial.print(DURACION_CICLO);
  Serial.println(" minutos");
  Serial.println("\nFases del ciclo:");
  Serial.print("1. Azul (Crecimiento): ");
  Serial.print(HORAS_AZUL);
  Serial.println(" minuto");
  Serial.print("2. Rojo (Desarrollo): ");
  Serial.print(HORAS_ROJO);
  Serial.println(" minuto");
  Serial.print("3. Violeta (Complemento): ");
  Serial.print(HORAS_VIOLETA);
  Serial.println(" minuto");
  Serial.print("4. Descanso: ");
  Serial.print(HORAS_DESCANSO);
  Serial.println(" minuto");
  Serial.println("===========================================\n");
}

void conectarWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Conectando WiFi");
  
  int intentos = 0;
  while (WiFi.status() != WL_CONNECTED && intentos < 20) {
    delay(500);
    Serial.print(".");
    intentos++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.println("WiFi conectado exitosamente");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Error conectando WiFi");
  }
}

void configurarFirebase() {
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;
  config.token_status_callback = tokenStatusCallback;
  
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
  
  // Inicializar valores por defecto en Firebase
  Firebase.RTDB.setBool(&fbdo, "/lechuga/control/automatico", true);
  Firebase.RTDB.setBool(&fbdo, "/lechuga/control/rojo", false);
  Firebase.RTDB.setBool(&fbdo, "/lechuga/control/azul", false);
  
  Serial.println("Firebase configurado exitosamente");
}

void iniciarSensor() {
  Wire.beginTransmission(BH1750_ADDRESS);
  Wire.write(0x10);
  if (Wire.endTransmission() == 0) {
    Serial.println("Sensor BH1750 iniciado correctamente");
    delay(200);
  } else {
    Serial.println("Error inicializando sensor BH1750");
  }
}
