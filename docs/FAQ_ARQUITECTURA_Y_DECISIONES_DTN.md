# Base de Conocimiento y FAQ: Arquitectura, Decisiones de Diseño y Razonamiento DTN sobre Meshtastic

**Proyecto de Título:** *Prototipo de comunicación DTN sobre LoRa para la persistencia de mensajes críticos en escenarios de emergencia con redes fragmentadas.*  
**Autor:** Rigoberto Aravena Miranda  
**Profesor Guía:** Mario Villanueva Alveal  
**Institución:** Universidad Católica de Temuco — Ingeniería Civil en Informática (INFO-1197)

---

## Índice Temático
1. [Diagnósticos Críticos y Soluciones en Hardware](#1-diagnósticos-críticos-y-soluciones-en-hardware)
   - [El misterio del retraso de ~3.5 minutos en la entrega](#11-el-misterio-del-retraso-de-35-minutos-en-la-entrega)
   - [La pantalla del emisor mostraba "0 online" pero el mensaje se entregaba](#12-la-pantalla-del-emisor-mostraba-0-online-pero-el-mensaje-se-entregaba)
   - [La hora aparecía en 00:00 fija en las pantallas OLED](#13-la-hora-aparecía-en-0000-fija-en-las-pantallas-oled)
   - [Sincronización horaria local de Chile](#14-sincronización-horaria-local-de-chile)
2. [Arquitectura de Red y Protocolo DTN](#2-arquitectura-de-red-y-protocolo-dtn)
   - [Mensajes Directos (DM / Unicast) vs Canales (LongFast / Broadcast)](#21-mensajes-directos-dm--unicast-vs-canales-longfast--broadcast)
   - [¿Por qué la App muestra "Relayed, not confirmed by recipient"?](#22-por-qué-la-app-muestra-relayed-not-confirmed-by-recipient)
   - [Diferencia entre un Repetidor Nativo de Meshtastic y la Mula de Datos DTN](#23-diferencia-entre-un-repetidor-nativo-de-meshtastic-y-la-mula-de-datos-dtn)
   - [Garantía de salto (hop_limit >= 1) al despachar desde Flash](#24-garantía-de-salto-hop_limit--1-al-despachar-desde-flash)
3. [Almacenamiento, Nomenclatura y Persistencia en LittleFS](#3-almacenamiento-nomenclatura-y-persistencia-en-littlefs)
   - [Nomenclatura de archivos en Flash y seguimiento de copias (Spray)](#31-nomenclatura-de-archivos-en-flash-y-seguimiento-de-copias-spray)
   - [Persistencia no volátil comprobada tras reinicio físico (OE1)](#32-persistencia-no-volátil-comprobada-tras-reinicio-físico-oe1)
4. [Transferencia de Custodia, Ciclo de Vida y Notificaciones de Entrega](#4-transferencia-de-custodia-ciclo-de-vida-y-notificaciones-de-entrega)
   - [¿Cómo se entera el emisor original si el paquete llegó al destinatario?](#41-cómo-se-entera-el-emisor-original-si-el-paquete-llegó-al-destinatario)
   - [¿Cómo y cuándo se borran los mensajes de la memoria Flash?](#42-cómo-y-cuándo-se-borran-los-mensajes-de-la-memoria-flash)
   - [¿Tener un temporizador (TTL) va en contra de la filosofía DTN?](#43-tener-un-temporizador-ttl-va-en-contra-de-la-filosofía-dtn)
   - [¿Qué ocurre con el ACK en el camino de regreso y qué muestra la App de Meshtastic?](#44-qué-ocurre-con-el-ack-en-el-camino-de-regreso-y-qué-muestra-la-app-de-meshtastic)
   - [Operación autónoma sin teléfono: ¿Se sincronizan los mensajes recibidos cuando la app se conecta más tarde?](#45-operación-autónoma-sin-teléfono-se-sincronizan-los-mensajes-recibidos-cuando-la-app-se-conecta-más-tarde)
   - [Marcas temporales: ¿Se muestra la hora de envío o de recepción? ¿Por qué la pantalla OLED muestra "hace X tiempo" y la App muestra la hora exacta?](#46-marcas-temporales-se-muestra-la-hora-de-envío-o-de-recepción-por-qué-la-pantalla-oled-muestra-hace-x-tiempo-y-la-app-muestra-la-hora-exacta)
   - [Protocolo Bidireccional DTN (Two-Way ACK Reverse Mule)](#47-protocolo-bidireccional-dtn-two-way-ack-reverse-mule)
   - [Política de Capacidad Flash FIFO (Drop Oldest) vs Temporizadores RTC](#48-política-de-capacidad-flash-fifo-drop-oldest-vs-temporizadores-rtc)
   - [Particionamiento de Flash: ¿Por qué los paquetes comparten LittleFS y no tienen una partición física separada?](#49-particionamiento-de-flash-por-qué-los-paquetes-comparten-littlefs-y-no-tienen-una-partición-física-separada)
   - [Vista en Pantalla OLED del Módulo DTN (drawDTNFrame en Posición Prioritaria)](#410-vista-en-pantalla-oled-del-módulo-dtn-drawdtnframe-en-posición-prioritaria)
   - [El Desafío de Enrutamiento Unicast en Meshtastic: Interceptación en NextHopRouter vs FloodingRouter](#411-el-desafío-de-enrutamiento-unicast-en-meshtastic-interceptación-en-nexthoprouter-vs-floodingrouter)
   - [Prevención de Auto-Intercepción de ACKs en el Receptor (!isFromUs en wantPacket)](#412-prevención-de-auto-intercepción-de-acks-en-el-receptor-isfromus-en-wantpacket)
   - [Coherencia Temporal en el Despacho de la Mula Inversa (stored_at_ms)](#413-coherencia-temporal-en-el-despacho-de-la-mula-inversa-stored_at_ms)
   - [Autolimpieza en Arranque de ACKs Residuales Locales (loadIndexFromFlash)](#414-autolimpieza-en-arranque-de-acks-residuales-locales-loadindexfromflash)
   - [Propagación de ACKs entre Múltiples Mulas y Manejo de Copias Huérfanas ("Zombies")](#415-propagación-de-acks-entre-múltiples-mulas-y-manejo-de-copias-huérfanas-zombies)
   - [Decisión de Diseño: Spray Asimétrico vs Simétrico (L_datos = 5 vs L_ACK = 5) y Certeza Operativa](#416-decisión-de-diseño-spray-asimétrico-vs-simétrico-l_datos--5-vs-l_ack--5-y-certeza-operativa)

---

## 1. Diagnósticos Críticos y Soluciones en Hardware

### 1.1. El misterio del retraso de ~3.5 minutos en la entrega
- **Problema Observado:** Al enviar un mensaje con el receptor apagado y encenderlo después, el mensaje tardaba invariablemente ~3.5 minutos (210 segundos) en entregarse, sin importar si el receptor se encendía de inmediato o tras esperar 45 segundos.
- **Causa Raíz Descubierta en el Código:**
  En src/mesh/TransmitHistory.h, existía una constante:
  cpp
  BOOT_RELATIVE_RECOVERY_WINDOW_SEC = 2 * 60; // 120 segundos
  
  En TransmitHistory.cpp (líneas 173–178), para nodos autónomos sin RTC/GPS (como el receptor al arrancar), el sistema detectaba que storedSeconds > now y devolvía millis(). Cuando NodeInfoModule::allocReply() consultaba millis() - lastNodeInfo, la resta daba 0 < 3000 ms, provocando que el firmware abortara silenciosamente la emisión de la baliza NodeInfo a los 5s, 65s y 125s de arranque. Solo tras expirar la ventana de recuperación (~180s a 210s) la placa receptora finalmente emitía su baliza LoRa.
- **Resolución Aplicada:**
  En src/modules/NodeInfoModule.cpp, se configuró la lógica para que cuando shorterTimeout esté activo (arranque inmediato a los 5s y difusión periódica cada 60s), se omita por completo la restricción de TransmitHistory. Tras esto, la entrega pasó a ocurrir en **~5 segundos** tras encender el nodo receptor.

### 1.2. La pantalla del emisor mostraba "0 online" pero el mensaje se entregaba
- **Problema Observado:** En la pantalla OLED del nodo emisor aparecía "0 online", a pesar de que el receptor estaba encendido y el mensaje se entregaba con éxito.
- **Causa Raíz:**
  La pantalla nativa de Meshtastic calcula los nodos en línea restando sinceLastSeen = getTime() - last_heard. El emisor, al estar conectado por Bluetooth al teléfono, tenía hora real Unix UTC (~1.79 mil millones de segundos, año 2026). El receptor autónomo arrancaba con tiempo relativo de encendido (~10 segundos). La resta daba una diferencia de ~56 años, haciendo que la interfaz gráfica creyera erróneamente que el nodo estaba inactivo.
- **Resolución y Aislamiento:**
  Nuestro módulo DTN fue diseñado de forma inmune a este error cosmético de la interfaz, ya que utiliza marcas de tiempo locales por tick de hardware (now - c.last_seen_ms <= 45000) registradas pasivamente al escuchar tráfico de radio real en updateNeighborContact().

### 1.3. La hora aparecía en 00:00 fija en las pantallas OLED
- **Problema Observado:** Al encender las placas sin conexión, el reloj mostraba 00:00 y no avanzaba.
- **Causa Raíz:**
  Las placas Heltec WiFi LoRa 32 V3 carecen de chip RTC con pila de respaldo (como un DS3231) y no disponen de GPS integrado. Al arrancar, getValidTime() retorna 0 porque la calidad del reloj es RTCQualityNone. Para no inducir a error mostrando años incorrectos (como 1970), Meshtastic deja 00:00 fijo como indicador de "reloj no sincronizado".
- **Resolución:**
  Basta con conectar la app de Meshtastic vía Bluetooth a una de las placas. La aplicación le transmite un paquete de administración set_time_only con la hora del teléfono, elevando la calidad del reloj a RTCQualityNTP y activando el avance normal del reloj.

### 1.4. Sincronización horaria local de Chile
- **Problema Observado:** Al sincronizar por Bluetooth, la hora mostrada no correspondía a la hora oficial de Chile continental.
- **Causa Raíz:** El firmware tenía como valor de reserva GMT0 (UTC universal sin desfase).
- **Resolución Aplicada:**
  En src/main.cpp (línea 872), se configuró la cadena estándar POSIX de Chile:
  cpp
  setenv("TZ", "CLT4CLST,M9.1.0/0,M4.1.0/0", 1);
  tzset();
  
  Esto ajusta automáticamente el horario de invierno (UTC-4) y el horario de verano (UTC-3) vigente en Chile.

---

## 2. Arquitectura de Red y Protocolo DTN

### 2.1. Mensajes Directos (DM / Unicast) vs Canales (LongFast / Broadcast)
- **Pregunta:** ¿Tiene sentido *Spray and Wait* en mensajes directos punto a punto? ¿O solo debería usarse en canales públicos?
- **Razonamiento Arquitectónico:**
  1. **En Mensajes Directos (DM):** Es donde *Spray and Wait* (Spyropoulos et al., 2005) cumple su máxima expresión teórica. Existe un origen $A$ y un destino final específico $C$ separados geográficamente. La mula $B$ recibe una copia de relevo, viaja físicamente hacia $C$, y al detectar pasivamente a $C$, le entrega el mensaje de forma individualizada. Permite verificar formalmente la identidad extremo a extremo y la transferencia de custodia mediante ACK explícito.
  2. **En Canales (Broadcast / LongFast):** El destino es 0xFFFFFFFF (NODENUM_BROADCAST). No existe un receptor único, por lo que no se pueden exigir ACKs (evitando tormentas de colisiones LoRa, tal como exige el requerimiento **RF-06**). Aquí *Spray and Wait* opera en **Prioridad 2 (Fase Spray)**: la mula lleva el boletín de emergencia y le entrega una copia a los primeros $L$ vecinos que encuentre en su camino, sin repetir transmisiones al mismo nodo.

### 2.2. ¿Por qué la App muestra "Relayed, not confirmed by recipient"?
- **Pregunta:** ¿Ese mensaje lo programamos nosotros o es nativo? Si es nativo, ¿por qué existe si Meshtastic no es DTN?
- **Razonamiento:**
  - El estado es nativo de Meshtastic. En una red malla sincrónica convencional, Meshtastic espera que existan repetidores activos en torres intermedias. Cuando el repetidor retransmite el paquete en el primer salto, el emisor lo escucha en el aire (*Implicit ACK*) y la app avisa: *"Relayed, not confirmed by recipient"*.
  - **La falla de Meshtastic nativo:** Meshtastic asume que la red está conectada en ese instante. Si el receptor final no está al alcance de radio en esos 2-3 segundos, el repetidor descarta el paquete de su memoria RAM volátil y el mensaje se pierde para siempre.
  - **La solución con nuestro DTN:** Nuestro módulo en la mula intercepta ese paquete en modo promiscuo y **lo salva en memoria Flash LittleFS**. Aunque la retransmisión instantánea se pierda en el vacío, la mula retiene el mensaje y lo transporta físicamente hasta encontrar al receptor final.

### 2.3. Diferencia entre un Repetidor Nativo de Meshtastic y la Mula de Datos DTN
| Característica | Repetidor Nativo Meshtastic | Mula de Datos DTN (Implementación) |
| :--- | :--- | :--- |
| **Persistencia** | RAM volátil (se borra al instante o al reiniciar) | Flash no volátil LittleFS (persiste apagados) |
| **Tiempo de retención** | Milisegundos | Minutos, horas o días (asíncrono) |
| **Mecanismo de reenvío** | Inundación sincrónica inmediata | Despacho reactivo ante contacto pasivo (*NodeDB*) |
| **Control de saturación** | Descarte por *hop limit* | Cota matemática de copias (*Spray and Wait* $L$) |
| **Confirmación de custodia** | Ninguna (mejor esfuerzo) | *RFC 5050 Custody Transfer* (ACK explícito/implícito) |

### 2.4. Garantía de salto (hop_limit >= 1) al despachar desde Flash
- **Problema Potencial:** Cuando una mula recibía un paquete cuyo hop_limit venía en 1, al ser procesado por el stack de red podía decrementarse a 0. Si luego se intentaba despachar desde Flash, paquetes con hop_limit == 0 podían ser filtrados por la interfaz de radio.
- **Resolución Aplicada:**
  En DTNModule::dispatchPacket() se forzó la condición:
  cpp
  if (p->hop_limit < 1) {
      p->hop_limit = 1;
  }
  
  Esto asegura que el transceptor SX1262 siempre inyecte el paquete al aire con validez de radio para el nodo receptor adyacente.

---

## 3. Almacenamiento, Nomenclatura y Persistencia en LittleFS

### 3.1. Nomenclatura de archivos en Flash y seguimiento de copias (Spray)
- **Pregunta:** ¿La ID del paquete va en el nombre del archivo solamente, o también en algún header/metadata dentro del archivo?
- **Respuesta Técnica:**
  **Va en ambos lugares por diseño eficiente:**
  1. **En el nombre del archivo (/dtn_s3_<packetId>_<sprayCount>.bin):**
     Permite que el sistema de archivos LittleFS inspeccione, liste, filtre y borre paquetes de forma instantánea al arrancar o recibir un ACK, **sin tener que deserializar con Nanopb el archivo completo de la memoria Flash** solo para saber su ID o estado de dispersión.
  2. **Dentro del contenido binario del archivo (Protobuf):**
     El archivo almacena la estructura serializada meshtastic_MeshPacket completa. En su interior, el campo nativo mp.id (entero de 32 bits), el remitente mp.from, el destinatario mp.to, las estampas de tiempo mp.rx_time, el límite de saltos mp.hop_limit y la carga útil cifrada (mp.payload) se conservan con fidelidad criptográfica y estructural absoluta.

### 3.2. Persistencia no volátil comprobada tras reinicio físico (OE1)
- **Evidencia Empírica:** Durante las pruebas en hardware, al apagar y encender físicamente la mula (DTN3), el nodo receptor (DTN2) recibió un mensaje antiguo que había quedado almacenado previamente.
- **Conclusión Académica:** Esto valida el **Objetivo Específico 1** y el requerimiento **RF-02**: el sistema de archivos LittleFS sobre Flash SPI retiene los paquetes Protobuf sin corrupción ni pérdida frente a pérdidas intempestivas de energía.

---

## 4. Transferencia de Custodia, Ciclo de Vida y Notificaciones de Entrega

### 4.1. ¿Cómo se entera el emisor original si el paquete llegó al destinatario?
- **Pregunta:** En una red desconectada, ¿el emisor o las mulas intermedias se enteran cuando el receptor finalmente recibe el mensaje?
- **Razonamiento DTN:**
  1. **En el momento de la entrega:**
     Cuando la mula $B$ llega donde está el receptor $C$ y le entrega el mensaje, $C$ emite un paquete ACK por radio LoRa. Como $B$ está en contacto físico con $C$, **la mula $B$ escucha el ACK de inmediato** (vía FloodingRouter::sniffReceived), lo que le permite borrar el archivo de su Flash (*Custodia completada*).
  2. **El emisor original ($A$):**
     Como $A$ se quedó atrás fuera de cobertura, **no puede enterarse instantáneamente**. En redes tolerantes al retardo no existe la telepatía ni enlaces mágicos fuera de línea de vista.
  3. **El Camino de Retorno (*Reverse Data Mule*):**
     Para que el emisor $A$ marque el doble check azul ("Entregado"), el ACK generado por $C$ debe viajar de regreso como un paquete DTN hacia $A$, ya sea porque la misma mula $B$ regresa físicamente hacia la zona de $A$, o porque otra persona/vehículo que se desplace en sentido contrario transporte el paquete de confirmación.

### 4.2. ¿Cómo y cuándo se borran los mensajes de la memoria Flash?
Existen dos mecanismos complementarios según el tipo de tráfico:
1. **Mensajes Directos (DMs con Custodia RFC 5050):**
   - Se borran en cuanto el custodio escucha el **ACK de confirmación** correspondiente al packetId (ya sea emitido directamente por el destinatario final o mediante una confirmación de relevo intermedio). La función DTNModule::finalizeCustody(packetId) invoca FSCom.remove(filename) y elimina la entrada del índice en RAM.
2. **Mensajes de Canal (Broadcast) y Paquetes No Confirmados:**
   - Como los canales públicos no generan ACKs para evitar tormentas de colisiones (**RF-06**), se dejan de transmitir activamente una vez que agotan sus cupones de dispersión (spray_count >= SPRAY_LIMIT).
   - Para su eliminación física de la memoria Flash, se utiliza la política determinista de capacidad **FIFO (Drop Oldest, MAX_STORED_PACKETS = 200)**. Cuando la cola en Flash alcanza el límite de seguridad de 200 paquetes, los más antiguos se eliminan automáticamente para dar cabida a nuevos reportes de emergencia, garantizando que el sistema de archivos nunca se sature sin depender de relojes de pared (ver Sección 4.8).

### 4.3. ¿Tener un mecanismo de purga o acotación (TTL / FIFO) va en contra de la filosofía DTN?
- **Pregunta:** ¿Purgar o expirar paquetes va en contra del propósito de DTN?
- **Respuesta Teórica y Normativa:**
  **No; todo lo contrario: la acotación de retención es un pilar obligatorio en la especificación formal de DTN.**
  - De acuerdo con el **RFC 5050 (Bundle Protocol Specification, Secciones 3.1 y 4.3)**, *absolutamente todo bundle DTN debe incluir una cota finita de retención (Creation Timestamp + Lifetime / Bounded Storage)*.
  - **Justificación Práctica en Desastres:** En escenarios de catástrofe, la memoria Flash de un microcontrolador es un recurso crítico y acotado (1.5 MB de LittleFS). Si una solicitud de auxilio o un reporte no puede entregarse (porque el destinatario o la infraestructura quedaron destruidos), retener ese paquete eternamente llenaría la memoria del dispositivo, impidiendo que nuevos mensajes de emergencia de sobrevivientes puedan guardarse.
  - **Adaptación a Nodos Embebidos Autónomos:** Si bien el RFC 5050 propone temporizadores de reloj de pared (TTL), en hardware de emergencia sin batería de respaldo RTC ni GPS, el reloj se reinicia a 00:00 con cada apagado o cambio de batería. Nuestra implementación materializa el principio de acotación del RFC 5050 mediante la **política FIFO de 200 paquetes** y el **límite de dispersión ($L=5$)**, logrando inmunidad frente a reinicios y garantizando almacenamiento seguro permanente.

### 4.4. ¿Qué ocurre con el ACK en el camino de regreso y qué muestra la App de Meshtastic?
- **Pregunta:** Si vuelvo a encender el nodo emisor o la mula vuelve donde está el emisor, ¿se verá reflejado un "Delivered" en verde o seguirá en "Relayed"?
- **Mecánica del Protocolo Meshtastic:**
  - Cuando el nodo emisor $A$ recibe un paquete ACK con request_id == mp.id, Meshtastic le notifica a la aplicación del teléfono vía Bluetooth el evento de confirmación final.
  - En la aplicación de Meshtastic, el estado del mensaje cambia de la nube/flechas (*"Relayed, not confirmed"*) a **"Delivered" / Doble check** (o checkmark con nube confirmada), confirmando que el paquete alcanzó el destino final.
- **Comportamiento en la Implementación DTN (Two-Way Reverse Mule Validado):**
  - El receptor $C$ emite su paquete de confirmación ROUTING_APP por radio LoRa tras recibir y descifrar el mensaje.
  - La mula $B$ escucha ese ACK por el aire, **finaliza su custodia local del mensaje de texto** (borrándolo de su Flash) e **interpeta el ACK como carga de retorno**, guardándolo en su LittleFS (/dtn_s3_<ack_id>_0.bin).
  - Cuando la mula $B$ se desplaza físicamente de regreso al área del emisor $A$, detecta su baliza en vivo y le entrega el ACK directamente.
  - El nodo emisor $A$ recibe el ACK, finaliza formalmente la custodia del mensaje original en su memoria Flash (finalizeCustody), y notifica de inmediato a la aplicación móvil Meshtastic vía Bluetooth.
  - En la aplicación del smartphone, el estado pasa de *"Relayed, not confirmed"* a **"Delivered" (Checkmark verde de confirmación definitiva)**, cerrando el ciclo completo en dos vías.

### 4.5. Operación autónoma sin teléfono: ¿Se sincronizan los mensajes recibidos cuando la app se conecta más tarde?
- **Pregunta:** ¿Es normal en rescate usar solo el microcontrolador con su pantalla? Si un mensaje llega al receptor sin tener el teléfono conectado por Bluetooth, ¿el mensaje se pierde para la app o se descarga cuando el teléfono se conecte más tarde?
- **Respuesta Técnica:**
  **Se sincroniza automáticamente en diferido.**
  1. **Visualización inmediata en pantalla OLED:**
     Cuando el mensaje llega al nodo receptor $C$, la pantalla OLED de la Heltec V3 lo dibuja inmediatamente (mostrando remitente, texto y hora). El rescatista puede leerlo directamente en la placa sin tocar su smartphone.
  2. **Cola en memoria para la App (toPhoneQueue):**
     Internamente, en MeshService::sendToPhone() (línea 334), el firmware coloca una copia de cada mensaje entrante en una cola circular en memoria RAM llamada toPhoneQueue.
  3. **Descarga automática al reconectar Bluetooth (PhoneAPI):**
     Cuando el usuario activa el Bluetooth y abre la aplicación de Meshtastic minutos u horas después, el protocolo BLE ejecuta la secuencia de drenado de mensajes pendientes (PhoneAPI::handleToRadio() invocando service->getForPhone()).
     Todos los mensajes que llegaron mientras el teléfono estaba desconectado **se transfieren en bloque al smartphone**, apareciendo en el historial de chat con su contenido y remitente intactos.
  4. **Cómo probarlo empíricamente:**
     Apagar el Bluetooth en el smartphone del receptor (o desemparejarlo) $\rightarrow$ Enviar el mensaje desde el emisor $A$ $\rightarrow$ La mula $B$ lo entrega a $C$ $\rightarrow$ Verificar que el texto aparece en la pantalla OLED de la placa $C$ $\rightarrow$ Posteriormente, encender el Bluetooth y abrir la app de Meshtastic en el teléfono receptor $\rightarrow$ Confirmar que el mensaje aparece de inmediato en el chat de la app.

### 4.6. Marcas temporales: ¿Se muestra la hora de envío o de recepción? ¿Por qué la pantalla OLED muestra "hace X tiempo" y la App muestra la hora exacta?
- **Pregunta:** ¿Dónde se ve la hora? En el microcontrolador parece decir solo hace cuánto tiempo llegó ("1 min", "5 sec"). ¿Esta estampa corresponde a la hora en que se recibió o a la hora en que se envió originalmente?
- **Respuesta Técnica:**
  **Se manejan dos marcas de tiempo distintas según el contexto (envío vs recepción):**
  1. **La marca de tiempo de envío original (meshtastic_MeshPacket.rx_time / App):**
     - Cuando el emisor redacta el mensaje en la aplicación del teléfono, la app le estampa la hora local exacta de creación (ej. 18:35:10). Esta estampa viaja codificada dentro del paquete.
     - Al llegar al teléfono del receptor (incluso horas después a través de una mula), la aplicación de Meshtastic lee esa estampa original de creación y muestra en el chat: *"18:35"*. De este modo, el rescatista sabe **a qué hora ocurrió la emergencia o se redactó el auxilio originalmente**.
  2. **La marca de tiempo en la pantalla OLED (MessageStore::assignTimestamp):**
     - En el firmware de la placa Heltec V3 ([MessageStore.cpp:69](file:///c:/Users/haunting/Documents/Codes/trabajo-titulo/firmware/src/MessageStore.cpp#L69)), cuando un mensaje es recibido físicamente por la radio, se le asigna la estampa local del momento de llegada.
     - **¿Por qué muestra "hace X segundos / minutos" en vez de la hora en el texto?**
       Por una restricción física de la pantalla: el display OLED es diminuto (0.96 pulgadas, 128x64 píxeles). En la cabecera del mensaje solo caben unos 15 a 20 caracteres para el nombre del remitente y el canal.
       En [MessageRenderer.cpp:502](file:///c:/Users/haunting/Documents/Codes/trabajo-titulo/firmware/src/graphics/draw/MessageRenderer.cpp#L502), el firmware convierte la diferencia de tiempo a un formato compacto relativo (5s, 1m, 2h) para que el rescatista sepa de un vistazo **hace cuánto tiempo entró ese mensaje a la placa**.
     - **¿Dónde ver la hora local completa en el microcontrolador?**
       Pulsando el botón de usuario (User Button) de la Heltec V3 para cambiar de pestaña en la pantalla OLED hasta llegar a la pantalla de **Reloj Digital (Digital Clock Frame)**, donde se muestra en números grandes la hora chilena local exacta (18:37:43) gracias a la sincronización de zona horaria que configuramos en el firmware.

### 4.7. Protocolo Bidireccional DTN (Two-Way ACK Reverse Mule)
- **Pregunta:** ¿Cómo viaja el ACK de confirmación de regreso al emisor original en una red fragmentada donde no hay enlace directo?
- **Diseño e Implementación:**
  1. **Captura Asíncrona del ACK en la Mula:**
     Cuando la mula $B$ entrega el mensaje al destinatario $C$, este emite un paquete meshtastic_PortNum_ROUTING_APP cuyo request_id corresponde al ID del mensaje recibido.
     - En FloodingRouter::sniffReceived, la mula invoca de inmediato `dtnModule->finalizeCustody(request_id)`, borrando el mensaje original de su Flash (finalizando formalmente la custodia según el RFC 5050).
     - Al mismo tiempo, en DTNModule::wantPacket, la mula intercepta este paquete ACK dirigido al emisor original $A$ (to != my_node_num) y lo almacena en su LittleFS como un nuevo paquete persistente en cola.
  2. **Transporte de Retorno (Mula Inversa):**
     Cuando la mula $B$ regresa al campamento base o entra en rango de cobertura del nodo emisor $A$:
     - El descubrimiento pasivo rápido (~5s) detecta la presencia de $A$ y despierta el hilo FreeRTOS de DTN.
     - La mula despacha el paquete ACK directamente a $A$ mediante dispatchPacket.
     - **Regla anti-tormentas:** Al despachar el ACK, el firmware fuerza p->want_ack = false, evitando que el ACK exija confirmación recursiva.
     - Una vez transmitido el ACK al emisor, la mula borra el archivo de su memoria Flash (finalizeCustody(msg.id)).
  3. **Actualización en la App del Emisor:**
     Al recibir el paquete ACK, el nodo $A$ detiene sus retransmisiones y notifica a la aplicación móvil Meshtastic por Bluetooth, cambiando el indicador visual del mensaje de *"Relayed, not confirmed"* a **"Delivered" (Checkmark de entrega final)**.

### 4.8. Política de Capacidad Flash FIFO (Drop Oldest) vs Temporizadores RTC
- **Pregunta:** ¿Por qué se utiliza una política FIFO (MAX_STORED_PACKETS = 200) en lugar de un temporizador de reloj de calendario (RTC) para purgar paquetes viejos?
- **Justificación de Ingeniería:**
  1. **Independencia de Relojes de Red en Desastres:**
     En una catástrofe, los microcontroladores autónomos pueden operar sin conexión a teléfonos ni GPS. Al encenderse, su reloj interno arranca en 00:00:00 (tiempo de uptime relativo). Un temporizador basado en fechas de calendario (ej. 24 horas reloj de pared) es volátil y se reinicia cada vez que se cambia la batería de la placa.
  2. **Garantía Estricta de No Saturación Flash:**
     Fijando una cota superior segura (MAX_STORED_PACKETS = 200), la partición LittleFS de 1.5MB nunca corre riesgo de saturarse o corromperse.
  3. **Prioridad a Información Crítica Reciente:**
     Si la cola se llena, la política FIFO descarta automáticamente el paquete más antiguo (stored_index.front()), garantizando que los nuevos reportes de rescate o alertas de emergencia siempre encuentren espacio disponible en memoria Flash.

### 4.9. Particionamiento de Flash: ¿Por qué los paquetes comparten LittleFS y no tienen una partición física separada?
- **Pregunta:** ¿No se supone que tenemos un espacio en memoria definido exclusivamente para los paquetes? ¿Por qué podrían llegar a llenar la Flash si no ponemos límite?
- **Estructura Física del Chip de Flash (8 MB):**
  En la placa Heltec WiFi LoRa 32 V3, el chip de memoria Flash SPI de 8 MB está dividido por hardware en las siguientes particiones fijas (partition-table-8MB.csv):
  1. nvs (20 KB): Parámetros de bajo nivel de Espressif (calibración RF, WiFi).
  2. otadata (8 KB): Punteros de arranque de actualización de firmware.
  3. app0 y app1 (3.2 MB cada una): Espacio para el código ejecutable C++ compilado del firmware.
  4. spiffs / LittleFS (**1.5 MB = 1.536 KB**): El sistema de archivos montado en /.
- **¿Cómo funciona el almacenamiento de paquetes DTN?**
  - **No existe una sub-partición física de hardware para DTN:** Crear una partición física fija en la tabla de particiones sería rígido e ineficiente (e.g., asignar estáticamente 500 KB que no se pueden usar para nada más y requerir un segundo manejador de montaje de disco).
  - En su lugar, el módulo DTN utiliza el sistema de archivos unificado LittleFS (FSCom), operando exactamente como una carpeta o directorio en un disco compartido.
  - **Archivos que coexisten en la misma partición de 1.5 MB:**
    - La base de datos de nodos conocidos (nodedb.proto / /db.proto).
    - Archivos de preferencias y configuración del radio.
    - Recursos estáticos del servidor web embebido.
    - Los paquetes DTN persistentes (/dtn_s3_X_Y.bin).
- **Por qué el límite FIFO es el que crea la "cuota virtual segura":**
  - Al ser un sistema de archivos compartido, si entraran miles de mensajes sin control, los archivos .bin podrían consumir todo el espacio libre de 1.5 MB, dejando en cero a nodedb.proto.
  - Al fijar la política FIFO en MAX_STORED_PACKETS = 200, el módulo DTN se autoimpone un **techo virtual máximo de ~150 a 200 KB** (un $10\%$ a $13\%$ de la partición).
  - De esta forma, se garantiza por diseño de software que el restante **$87\%$ de la Flash permanezca permanentemente disponible e intocable** para Meshtastic y para los algoritmos de nivelación de desgaste (*wear-leveling*).

### 4.10. Vista en Pantalla OLED del Módulo DTN (drawDTNFrame en Posición Prioritaria)
- **Pregunta:** ¿Cómo se integra la vista de estado DTN en la pantalla OLED de la placa Heltec V3 y por qué se ubica inmediatamente después de los mensajes de texto?
- **Orden Secuencial de Vistas en el Carrusel:**
  - En Screen.cpp, el ciclo del carrusel de pantallas del microcontrolador se define en Screen::setFrames().
  - Para brindar máxima ergonomía y visibilidad al operador de rescate en terreno, la pantalla de DTN se configuró en **posición 3**, inmediatamente después de los mensajes de texto:
    1. **Vista 1 (Home):** Resumen del nodo local, nombre de usuario y batería.
    2. **Vista 2 (Mensajes de Texto):** Últimos mensajes recibidos (MessageRenderer::drawTextMessageFrame).
    3. **Vista 3 (Custodia DTN):** Estado de retención física de paquetes y contactos en vivo (DTNModule::drawDTNFrame).
    4. **Vistas 4+:** Lista de nodos descubiertos, estadísticas de LoRa y parámetros de sistema.
- **Información Desplegada en la Pantalla OLED (128x64 px):**
  1. **Encabezado Estándar (graphics::drawCommonHeader):** Título "Custodia DTN" centrado junto al nivel de batería y reloj RTC.
  2. **Línea 1 (En Flash: X / 200):** Muestra en tiempo real la cantidad de paquetes críticos custodiados actualmente en el sistema de archivos LittleFS frente al límite de seguridad FIFO.
  3. **Línea 2 (Vecinos activos: Y):** Cantidad de nodos vivos escuchados por radio en la ventana de oportunidad actual (45 segundos).
  4. **Línea 3 (Max. copias: 5):** Límite máximo de réplicas configurado para el algoritmo *Spray and Wait*.
  5. **Línea 4 (Estado: En espera / Estado: Custodiando):** Indicador visual inmediato del estado operativo del nodo.
  6. **Pie Estándar (graphics::drawCommonFooter):** Puntos de paginación e iconos de navegación.

### 4.11. El Desafío de Enrutamiento Unicast en Meshtastic: Interceptación en NextHopRouter vs FloodingRouter
- **Pregunta:** ¿Por qué fue necesario intervenir NextHopRouter.cpp y no bastaba con FloodingRouter.cpp para que la Mula liberara la custodia al escuchar el ACK del Receptor?
- **El Desafío Arquitectural:**
  - En un escenario fragmentado, el Nodo Emisor (A) no tiene línea de visión con el Receptor (C). La Mula (B) transporta físicamente el mensaje hacia C.
  - Al recibir el mensaje, el Receptor C emite un paquete ACK de confirmación dirigido a A (p->to = A).
  - Como el mensaje es unicast (!isBroadcast(p->to)), el enrutamiento nativo de Meshtastic en la Mula se deriva a NextHopRouter::sniffReceived, donde las confirmaciones no destinadas al nodo local no invocaban la liberación de custodia.
  - Asimismo, si la Mula no capturaba y retenía el paquete ACK como carga de retorno, el Emisor A permanecía custodiando indefinidamente el mensaje original en Flash y la aplicación de usuario quedaba atascada en estado *Relayed*.
- **Mecanismo de Resolución Implementado:**
  1. **Finalización en la Mula (NextHopRouter y DTNModule::handleReceived):** Al escuchar el ACK emitido por C, la Mula detecta que el mensaje original que custodiaba fue entregado exitosamente al destinatario final (it->to == fromNode). Inmediatamente ejecuta finalizeCustody(mp.decoded.request_id, mp.from), purgando el archivo de texto de LittleFS (1 -> 0).
  2. **Persistencia del ACK de Retorno:** En la misma recepción, DTNModule::handleReceived intercepta el paquete ACK dirigido a A (meshtastic_PortNum_ROUTING_APP) y lo almacena en su memoria Flash como carga de retorno hacia el Emisor original (0 -> 1).
  3. **Entrega del ACK y Cierre en el Emisor:** Cuando la Mula regresa al área del Emisor A, despacha el ACK. Al recibirlo, el Emisor A ejecuta finalizeCustody, liberando su copia en Flash (1 -> 0), y transmite el ACK a la interfaz de usuario, actualizando el estado de la aplicación a **Delivered** (confirmado) y evitando retransmisiones duplicadas.

### 4.12. Prevención de Auto-Intercepción de ACKs en el Receptor (!isFromUs en wantPacket)
- **Problema Observado:** Durante la validación en hardware del Paso 3, tras entregar la Mula el mensaje al Receptor (C), el display del Receptor indicaba En Flash: 1 / 200 en lugar de 0 / 200.
- **Causa Raíz:**
  - Al recibir el mensaje de texto, la pila de enrutamiento del Receptor C genera de manera reactiva un paquete de confirmación ROUTING_APP dirigido al Emisor original A (p->to = A, p->from = C).
  - En la implementación inicial de DTNModule::wantPacket, la condición para capturar ACKs de terceros evaluaba:
    cpp
    if (p->decoded.portnum == meshtastic_PortNum_ROUTING_APP && p->decoded.request_id != 0 &&
        p->to != myNodeInfo.my_node_num && !isBroadcast(p->to))
    
  - Como el paquete estaba dirigido a A (p->to != C), el propio Receptor C interpretaba erróneamente su propio ACK saliente como si fuera un paquete recibido de un tercero y lo guardaba en su propia memoria Flash.
- **Resolución Aplicada:**
  - Se incorporó la condición !isFromUs(p) en wantPacket. De esta forma, el Receptor emite el ACK directamente por la interfaz de radio LoRa sin retenerlo localmente, manteniendo su contador de Flash limpiamente en 0 / 200. La Mula en tránsito, al recibirlo por el aire (donde !isFromUs(p) sí se cumple), lo captura y lo almacena para transportarlo de regreso al Emisor.

### 4.13. Coherencia Temporal en el Despacho de la Mula Inversa (stored_at_ms)
- **Problema Observado:** En pruebas donde la Mula (B) había estado en contacto reciente con el Emisor (A) antes de encontrarse con el Receptor (C), al capturar el ACK emitido por C, la Mula lo purgaba o lo despachaba inmediatamente creyendo erróneamente que A seguía en rango.
- **Causa Raíz:**
  - La tabla de contactos pasivos mantiene la presencia de un nodo como válida durante una ventana de oportunidad (CONTACT_MAX_AGE_SECS = 45 segundos).
  - Si el desplazamiento físico o la transición entre nodos tomaba menos de 45 segundos, isValidNeighbor(it->to) retornaba true para el Emisor A con base en la baliza escuchada antes del encuentro con C, provocando un falso despacho inmediato cuando A ya no estaba al alcance de radio.
- **Resolución Aplicada:**
  - Se añadió el campo uint32_t stored_at_ms = 0; en el índice de paquetes retenidos (DTNMessageIndex).
  - Al ingresar un paquete a Flash, se estampa entry.stored_at_ms = millis().
  - La función de validación vecinal isValidNeighbor(uint32_t nodeNum, uint32_t minSeenMs) exige que la última baliza escuchada del contacto (c.last_seen_ms) sea estrictamente posterior al momento en que el paquete fue ingresado a la Flash (c.last_seen_ms >= minSeenMs).
  - Esto garantiza que una Mula solo despachará un ACK de retorno si escucha un **nuevo contacto en vivo** del Emisor posterior a la recepción del ACK, eliminando por completo falsos despachos basados en contactos residuales del pasado.

### 4.14. Autolimpieza en Arranque de ACKs Residuales Locales (loadIndexFromFlash)
- **Problema de Transición:** Al actualizar el firmware en nodos que habían participado en pruebas anteriores (donde el receptor había auto-interceptado su propio ACK saliente), el archivo binario persistía en la partición LittleFS (/dtn_s3_X_Y.bin), cargándose en el arranque y mostrando erróneamente En Flash: 1 / 200.
- **Causa Raíz:**
  - loadIndexFromFlash reconstruía el índice en RAM a partir de cualquier archivo existente con el prefijo /dtn_s3_.
  - Aunque wantPacket ya evitaba guardar nuevos ACKs propios, los archivos creados en versiones anteriores seguían existiendo físicamente en Flash.
- **Resolución Aplicada en [DTNModule.cpp:70](file:///c:/Users/haunting/Documents/Codes/trabajo-titulo/firmware/src/modules/DTNModule.cpp#L70):**
  - Durante la secuencia de arranque, al deserializar cada paquete con Nanopb, se evalúa:
    ```cpp
    if ((isFromUs(&mp) || mp.from == myNodeInfo.my_node_num) &&
        mp.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
        mp.decoded.portnum == meshtastic_PortNum_ROUTING_APP) {
        LOG_INFO("DTN: Purgando ACK propio residual: %s", file.file_name);
        FSCom.remove(file.file_name);
        continue;
    }
    ```
    
  - Si un paquete almacenado corresponde a un ACK de enrutamiento generado por el propio nodo, se borra de inmediato de LittleFS. Esto garantiza que cualquier nodo receptor siempre inicie limpio (0 / 200) sin necesidad de formatear la partición ni perder sus configuraciones (config.proto, claves criptográficas o región LoRa).

### 4.15. Propagación de ACKs entre Múltiples Mulas y Manejo de Copias Huérfanas ("Zombies")
- **Pregunta:** ¿El ACK se propaga entre mulas bastando con que no lo tuviesen antes, o es necesario que hayan tenido la custodia del paquete original? ¿Qué ocurre si el emisor original recibe el ACK a través de una mula y otras mulas se quedan con copias del ACK en Flash?
- **Mecánica del Protocolo y Análisis de Red:**
  1. **Relevo Oportunista Abierto (No condicionado al paquete de ida):**
     - En wantPacket y handleReceived, cualquier nodo intermedio (mula) que escuche un ACK dirigido a un tercero lo almacena si no lo tenía previamente (!isPacketStored).
     - **Justificación DTN:** No se exige haber tenido el paquete de ida porque en una catástrofe real las rutas son asimétricas. Si la Mula 1 (que entregó el mensaje) se queda sin batería en el regreso, puede traspasarle el ACK a una patrulla (Mula 2) que jamás vio el mensaje original, permitiendo que la confirmación continúe su viaje hacia el campamento base.
  2. **Prevención del "ACK del ACK" (Bucle Infinito):**
     - Al despachar un ACK en `dispatchPacket`, el firmware fuerza estrictamente:
       ```cpp
       p->want_ack = false;
       ```
     - En la arquitectura de Meshtastic, ningún nodo genera acuses de recibo en respuesta a un paquete `ROUTING_APP`. El ACK es un paquete terminal de control.
  3. **Idempotencia en Entrega Tardía:**
     - Si la Mula 1 ya entregó el ACK al Emisor, y horas más tarde la Mula 2 llega al campamento base y le entrega su copia del ACK al Emisor:
       - La Mula 2 despacha el ACK al Emisor y borra el archivo de su memoria Flash (`finalizeCustody`), quedando limpia (`0 / 200`).
       - El Emisor recibe el ACK repetido: como ya había liberado el mensaje original previamente, `finalizeCustody` no encuentra nada pendiente y la operación se resuelve de manera segura y transparente.
  4. **Limpieza Pasiva por Escucha (*Overhearing*):**
     - Si una mula que todavía transporta el mensaje de texto original escucha por radio el ACK emitido por el receptor o por otra mula, ejecuta de inmediato `finalizeCustody(request_id)` y descarta el mensaje de texto de su Flash, previniendo entregas redundantes.
  5. **Llegada Tardía de Mulas con Copias del Mensaje de Datos al Receptor:**
     - Si una mula que no escuchó el ACK llega horas después donde el Receptor e intenta entregarle una copia residual del paquete de texto:
       - El motor de deduplicación nativo de Meshtastic en el Receptor (`alreadyReceived` / historial de hashes) identifica que el `packetId` ya fue procesado y descarta el payload, impidiendo que el rescatista reciba alertas o mensajes duplicados en pantalla.
       - De manera reactiva, el Receptor emite el ACK de confirmación.
       - Al escucharlo, la mula tardía ejecuta `finalizeCustody(mp.id)`, purgando de inmediato el archivo de su memoria Flash (`1 -> 0`) y quedando limpia para nuevas misiones.
  6. **Mulas Aisladas y Política FIFO:**
     - Si una mula quedó completamente aislada y nunca se reencontró ni con el Emisor ni con el Receptor, los paquetes residuales (datos o ACKs) no permanecen para siempre: la política determinista FIFO de 200 paquetes descarta automáticamente el registro más antiguo (*Drop Oldest*) cuando nuevos eventos de emergencia ocupen el buffer.

### 4.16. Decisión de Diseño: Spray Asimétrico vs Simétrico ($L_{datos} = 5$ vs $L_{ACK} = 5$) y Certeza Operativa
- **Pregunta:** ¿Vale la pena tener copias del ACK en Flash y transmitirlas por radio solo para "limpiar" un paquete en el emisor? ¿Por qué se mantiene $L = 5$ para el ACK en vez de reducirlo a 1 ó 3?
- **Justificación de Ingeniería:**
  1. **El valor del ACK es "Certeza Operativa en Rescate", no solo liberar memoria:**
     - Si el Emisor es el Comité de Operaciones de Emergencia (COE) enviando una orden de evacuación o solicitud médica, un estado indefinido en la app (*"Relayed, not confirmed"*) genera incertidumbre operativa crítica (¿recibieron la orden o la patrulla pereció en la ruta?).
     - La llegada del ACK confirma con certeza criptográfica (verificada por Curve25519) que la orden fue recibida, permitiendo tomar decisiones tácticas certeras y deteniendo retransmisiones redundantes de auxilio.
  2. **Asimetría de Carga Real (Flash vs Espectro LoRa):**
     - **En Memoria Flash:** Un mensaje de texto cifrado ocupa entre 80 y 120 bytes; un ACK mide apenas **34 a 58 bytes**. Cinco copias de un ACK consumen menos de 200 bytes en una partición de 1.500.000 bytes ($0.01\%$). El consumo de Flash es despreciable.
     - **En Espectro Radioeléctrico (*Airtime*):** El paquete de datos toma ~927 ms de transmisión continua, mientras que el paquete ACK toma solo **~477 ms** (la mitad del tiempo al aire).
  3. **La Cota $L=5$ es un Techo Máximo, no una Ráfaga Obligatoria:**
     - En el algoritmo *Spray and Wait*, las copias solo se generan si la mula se cruza físicamente con nuevos vecinos en el camino.
     - En cuanto la mula entra en contacto con el Emisor original (Prioridad 1: Destino Final), **la fase Spray se interrumpe inmediatamente y el paquete se borra de la Flash**. En la práctica real en terreno, la entrega se concreta casi siempre en la copia 1 ó 2.
  4. **Principio de Simplicidad Arquitectural (KISS):**
     - Mantener un parámetro canónico unificado ($L = 5$) alineado con la literatura fundacional (Spyropoulos et al., 2005) garantiza robustez en microcontroladores con recursos limitados, evitando divergencias complejas de estado entre canales de ida y vuelta.
