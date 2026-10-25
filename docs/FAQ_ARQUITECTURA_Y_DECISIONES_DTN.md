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

---

## 1. Diagnósticos Críticos y Soluciones en Hardware

### 1.1. El misterio del retraso de ~3.5 minutos en la entrega
- **Problema Observado:** Al enviar un mensaje con el receptor apagado y encenderlo después, el mensaje tardaba invariablemente ~3.5 minutos (210 segundos) en entregarse, sin importar si el receptor se encendía de inmediato o tras esperar 45 segundos.
- **Causa Raíz Descubierta en el Código:**
  En `src/mesh/TransmitHistory.h`, existía una constante:
  ```cpp
  BOOT_RELATIVE_RECOVERY_WINDOW_SEC = 2 * 60; // 120 segundos
  ```
  En `TransmitHistory.cpp` (líneas 173–178), para nodos autónomos sin RTC/GPS (como el receptor al arrancar), el sistema detectaba que `storedSeconds > now` y devolvía `millis()`. Cuando `NodeInfoModule::allocReply()` consultaba `millis() - lastNodeInfo`, la resta daba `0 < 3000 ms`, provocando que el firmware abortara silenciosamente la emisión de la baliza `NodeInfo` a los 5s, 65s y 125s de arranque. Solo tras expirar la ventana de recuperación (~180s a 210s) la placa receptora finalmente emitía su baliza LoRa.
- **Resolución Aplicada:**
  En `src/modules/NodeInfoModule.cpp`, se configuró la lógica para que cuando `shorterTimeout` esté activo (arranque inmediato a los 5s y difusión periódica cada 60s), se omita por completo la restricción de `TransmitHistory`. Tras esto, la entrega pasó a ocurrir en **~5 segundos** tras encender el nodo receptor.

### 1.2. La pantalla del emisor mostraba "0 online" pero el mensaje se entregaba
- **Problema Observado:** En la pantalla OLED del nodo emisor aparecía `"0 online"`, a pesar de que el receptor estaba encendido y el mensaje se entregaba con éxito.
- **Causa Raíz:**
  La pantalla nativa de Meshtastic calcula los nodos en línea restando `sinceLastSeen = getTime() - last_heard`. El emisor, al estar conectado por Bluetooth al teléfono, tenía hora real Unix UTC (~1.79 mil millones de segundos, año 2026). El receptor autónomo arrancaba con tiempo relativo de encendido (~10 segundos). La resta daba una diferencia de ~56 años, haciendo que la interfaz gráfica creyera erróneamente que el nodo estaba inactivo.
- **Resolución y Aislamiento:**
  Nuestro módulo DTN fue diseñado de forma inmune a este error cosmético de la interfaz, ya que utiliza marcas de tiempo locales por tick de hardware (`now - c.last_seen_ms <= 45000`) registradas pasivamente al escuchar tráfico de radio real en `updateNeighborContact()`.

### 1.3. La hora aparecía en 00:00 fija en las pantallas OLED
- **Problema Observado:** Al encender las placas sin conexión, el reloj mostraba `00:00` y no avanzaba.
- **Causa Raíz:**
  Las placas Heltec WiFi LoRa 32 V3 carecen de chip RTC con pila de respaldo (como un DS3231) y no disponen de GPS integrado. Al arrancar, `getValidTime()` retorna `0` porque la calidad del reloj es `RTCQualityNone`. Para no inducir a error mostrando años incorrectos (como 1970), Meshtastic deja `00:00` fijo como indicador de "reloj no sincronizado".
- **Resolución:**
  Basta con conectar la app de Meshtastic vía Bluetooth a una de las placas. La aplicación le transmite un paquete de administración `set_time_only` con la hora del teléfono, elevando la calidad del reloj a `RTCQualityNTP` y activando el avance normal del reloj.

### 1.4. Sincronización horaria local de Chile
- **Problema Observado:** Al sincronizar por Bluetooth, la hora mostrada no correspondía a la hora oficial de Chile continental.
- **Causa Raíz:** El firmware tenía como valor de reserva `GMT0` (UTC universal sin desfase).
- **Resolución Aplicada:**
  En `src/main.cpp` (línea 872), se configuró la cadena estándar POSIX de Chile:
  ```cpp
  setenv("TZ", "CLT4CLST,M9.1.0/0,M4.1.0/0", 1);
  tzset();
  ```
  Esto ajusta automáticamente el horario de invierno (UTC-4) y el horario de verano (UTC-3) vigente en Chile.

---

## 2. Arquitectura de Red y Protocolo DTN

### 2.1. Mensajes Directos (DM / Unicast) vs Canales (LongFast / Broadcast)
- **Pregunta:** ¿Tiene sentido *Spray and Wait* en mensajes directos punto a punto? ¿O solo debería usarse en canales públicos?
- **Razonamiento Arquitectónico:**
  1. **En Mensajes Directos (DM):** Es donde *Spray and Wait* (Spyropoulos et al., 2005) cumple su máxima expresión teórica. Existe un origen $A$ y un destino final específico $C$ separados geográficamente. La mula $B$ recibe una copia de relevo, viaja físicamente hacia $C$, y al detectar pasivamente a $C$, le entrega el mensaje de forma individualizada. Permite verificar formalmente la identidad extremo a extremo y la transferencia de custodia mediante ACK explícito.
  2. **En Canales (Broadcast / LongFast):** El destino es `0xFFFFFFFF` (`NODENUM_BROADCAST`). No existe un receptor único, por lo que no se pueden exigir ACKs (evitando tormentas de colisiones LoRa, tal como exige el requerimiento **RF-06**). Aquí *Spray and Wait* opera en **Prioridad 2 (Fase Spray)**: la mula lleva el boletín de emergencia y le entrega una copia a los primeros $L$ vecinos que encuentre en su camino, sin repetir transmisiones al mismo nodo.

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

### 2.4. Garantía de salto (`hop_limit >= 1`) al despachar desde Flash
- **Problema Potencial:** Cuando una mula recibía un paquete cuyo `hop_limit` venía en `1`, al ser procesado por el stack de red podía decrementarse a `0`. Si luego se intentaba despachar desde Flash, paquetes con `hop_limit == 0` podían ser filtrados por la interfaz de radio.
- **Resolución Aplicada:**
  En `DTNModule::dispatchPacket()` se forzó la condición:
  ```cpp
  if (p->hop_limit < 1) {
      p->hop_limit = 1;
  }
  ```
  Esto asegura que el transceptor SX1262 siempre inyecte el paquete al aire con validez de radio para el nodo receptor adyacente.

---

## 3. Almacenamiento, Nomenclatura y Persistencia en LittleFS

### 3.1. Nomenclatura de archivos en Flash y seguimiento de copias (Spray)
- **Pregunta:** ¿La ID del paquete va en el nombre del archivo solamente, o también en algún header/metadata dentro del archivo?
- **Respuesta Técnica:**
  **Va en ambos lugares por diseño eficiente:**
  1. **En el nombre del archivo (`/dtn_s3_<packetId>_<sprayCount>.bin`):**
     Permite que el sistema de archivos LittleFS inspeccione, liste, filtre y borre paquetes de forma instantánea al arrancar o recibir un ACK, **sin tener que deserializar con Nanopb el archivo completo de la memoria Flash** solo para saber su ID o estado de dispersión.
  2. **Dentro del contenido binario del archivo (Protobuf):**
     El archivo almacena la estructura serializada `meshtastic_MeshPacket` completa. En su interior, el campo nativo `mp.id` (entero de 32 bits), el remitente `mp.from`, el destinatario `mp.to`, las estampas de tiempo `mp.rx_time`, el límite de saltos `mp.hop_limit` y la carga útil cifrada (`mp.payload`) se conservan con fidelidad criptográfica y estructural absoluta.

### 3.2. Persistencia no volátil comprobada tras reinicio físico (OE1)
- **Evidencia Empírica:** Durante las pruebas en hardware, al apagar y encender físicamente la mula (DTN3), el nodo receptor (DTN2) recibió un mensaje antiguo que había quedado almacenado previamente.
- **Conclusión Académica:** Esto valida el **Objetivo Específico 1** y el requerimiento **RF-02**: el sistema de archivos LittleFS sobre Flash SPI retiene los paquetes Protobuf sin corrupción ni pérdida frente a pérdidas intempestivas de energía.

---

## 4. Transferencia de Custodia, Ciclo de Vida y Notificaciones de Entrega

### 4.1. ¿Cómo se entera el emisor original si el paquete llegó al destinatario?
- **Pregunta:** En una red desconectada, ¿el emisor o las mulas intermedias se enteran cuando el receptor finalmente recibe el mensaje?
- **Razonamiento DTN:**
  1. **En el momento de la entrega:**
     Cuando la mula $B$ llega donde está el receptor $C$ y le entrega el mensaje, $C$ emite un paquete ACK por radio LoRa. Como $B$ está en contacto físico con $C$, **la mula $B$ escucha el ACK de inmediato** (vía `FloodingRouter::sniffReceived`), lo que le permite borrar el archivo de su Flash (*Custodia completada*).
  2. **El emisor original ($A$):**
     Como $A$ se quedó atrás fuera de cobertura, **no puede enterarse instantáneamente**. En redes tolerantes al retardo no existe la telepatía ni enlaces mágicos fuera de línea de vista.
  3. **El Camino de Retorno (*Reverse Data Mule*):**
     Para que el emisor $A$ marque el doble check azul ("Entregado"), el ACK generado por $C$ debe viajar de regreso como un paquete DTN hacia $A$, ya sea porque la misma mula $B$ regresa físicamente hacia la zona de $A$, o porque otra persona/vehículo que se desplace en sentido contrario transporte el paquete de confirmación.

### 4.2. ¿Cómo y cuándo se borran los mensajes de la memoria Flash?
Existen dos mecanismos complementarios según el tipo de tráfico:
1. **Mensajes Directos (DMs con Custodia RFC 5050):**
   - Se borran en cuanto el custodio escucha el **ACK de confirmación** correspondiente al `packetId` (ya sea emitido directamente por el destinatario final o mediante una confirmación de relevo intermedio). La función `DTNModule::finalizeCustody(packetId)` invoca `FSCom.remove(filename)` y elimina la entrada del índice en RAM.
2. **Mensajes de Canal (Broadcast):**
   - Como no generan ACKs para evitar saturación del espectro (**RF-06**), se dejan de transmitir activamente una vez que agotan sus cupones de Spray (`spray_count >= SPRAY_LIMIT`).
   - Para su eliminación física de la memoria Flash, se utiliza una política de expiración por tiempo de vida (**TTL**).

### 4.3. ¿Tener un temporizador (TTL) va en contra de la filosofía DTN?
- **Pregunta:** ¿Tener un timer para purgar paquetes va en contra del propósito de DTN?
- **Respuesta Teórica y Normativa:**
  **No; todo lo contrario: el TTL es un pilar obligatorio en la especificación formal de DTN.**
  - De acuerdo con el **RFC 5050 (Bundle Protocol Specification, Secciones 3.1 y 4.3)**, *absolutamente todo bundle DTN debe incluir un tiempo de expiración (Creation Timestamp + Lifetime)*.
  - **Justificación Práctica:** En escenarios de desastre, la capacidad de almacenamiento de un microcontrolador es acotada (1MB de LittleFS). Si una solicitud de auxilio o un reporte no pudo entregarse tras 24 o 48 horas (porque el destinatario quedó sepultado o destruido), retener ese paquete eternamente llenaría la memoria del dispositivo, impidiendo que nuevos mensajes de emergencia puedan guardarse.
  - Por ende, purgar paquetes que superen su ventana de utilidad operacional (TTL) es indispensable y plenamente conforme con el estándar internacional de Redes Tolerantes al Retardo.

### 4.4. ¿Qué ocurre con el ACK en el camino de regreso y qué muestra la App de Meshtastic?
- **Pregunta:** Si vuelvo a encender el nodo emisor o la mula vuelve donde está el emisor, ¿se verá reflejado un "Delivered" en verde o seguirá en "Relayed"?
- **Mecánica del Protocolo Meshtastic:**
  - Cuando el nodo emisor $A$ recibe un paquete ACK con `request_id == mp.id`, Meshtastic le notifica a la aplicación del teléfono vía Bluetooth el evento de confirmación final.
  - En la aplicación de Meshtastic, el estado del mensaje cambia de la nube/flechas (*"Relayed, not confirmed"*) a **"Delivered" / Doble check** (o checkmark con nube confirmada), confirmando que el paquete alcanzó el destino final.
- **Detalle de la Mula en la Implementación Actual:**
  - En la versión actual, el receptor $C$ emite su ACK por radio LoRa en tiempo real con alcance de 1 salto hacia atrás.
  - La mula $B$ escucha ese ACK y finaliza su custodia local (borrando el mensaje de Flash).
  - Si el emisor $A$ estaba apagado o lejos cuando $C$ emitió el ACK, ese paquete de ACK de radio convencional no fue guardado en la Flash de la mula porque el filtro de entrada de DTN actualmente retiene mensajes de texto (`TEXT_MESSAGE_APP` y paquetes cifrados `encrypted_tag`), pero no paquetes de señalización pura (`ROUTING_APP`).
  - Para que la mula pueda retener y transportar asíncronamente el ACK de vuelta en su Flash hasta encontrar al emisor $A$, basta con permitir que el módulo DTN también capture y custodie paquetes `ROUTING_APP` de tipo ACK dirigidos a nodos que no sean ella misma.

### 4.5. Operación autónoma sin teléfono: ¿Se sincronizan los mensajes recibidos cuando la app se conecta más tarde?
- **Pregunta:** ¿Es normal en rescate usar solo el microcontrolador con su pantalla? Si un mensaje llega al receptor sin tener el teléfono conectado por Bluetooth, ¿el mensaje se pierde para la app o se descarga cuando el teléfono se conecte más tarde?
- **Respuesta Técnica:**
  **Se sincroniza automáticamente en diferido.**
  1. **Visualización inmediata en pantalla OLED:**
     Cuando el mensaje llega al nodo receptor $C$, la pantalla OLED de la Heltec V3 lo dibuja inmediatamente (mostrando remitente, texto y hora). El rescatista puede leerlo directamente en la placa sin tocar su smartphone.
  2. **Cola en memoria para la App (`toPhoneQueue`):**
     Internamente, en `MeshService::sendToPhone()` (línea 334), el firmware coloca una copia de cada mensaje entrante en una cola circular en memoria RAM llamada `toPhoneQueue`.
  3. **Descarga automática al reconectar Bluetooth (`PhoneAPI`):**
     Cuando el usuario activa el Bluetooth y abre la aplicación de Meshtastic minutos u horas después, el protocolo BLE ejecuta la secuencia de drenado de mensajes pendientes (`PhoneAPI::handleToRadio()` invocando `service->getForPhone()`).
     Todos los mensajes que llegaron mientras el teléfono estaba desconectado **se transfieren en bloque al smartphone**, apareciendo en el historial de chat con su contenido y remitente intactos.
  4. **Cómo probarlo empíricamente:**
     Apagar el Bluetooth en el smartphone del receptor (o desemparejarlo) $\rightarrow$ Enviar el mensaje desde el emisor $A$ $\rightarrow$ La mula $B$ lo entrega a $C$ $\rightarrow$ Verificar que el texto aparece en la pantalla OLED de la placa $C$ $\rightarrow$ Posteriormente, encender el Bluetooth y abrir la app de Meshtastic en el teléfono receptor $\rightarrow$ Confirmar que el mensaje aparece de inmediato en el chat de la app.

### 4.6. Marcas temporales: ¿Se muestra la hora de envío o de recepción? ¿Por qué la pantalla OLED muestra "hace X tiempo" y la App muestra la hora exacta?
- **Pregunta:** ¿Dónde se ve la hora? En el microcontrolador parece decir solo hace cuánto tiempo llegó ("1 min", "5 sec"). ¿Esta estampa corresponde a la hora en que se recibió o a la hora en que se envió originalmente?
- **Respuesta Técnica:**
  **Se manejan dos marcas de tiempo distintas según el contexto (envío vs recepción):**
  1. **La marca de tiempo de envío original (`meshtastic_MeshPacket.rx_time` / App):**
     - Cuando el emisor redacta el mensaje en la aplicación del teléfono, la app le estampa la hora local exacta de creación (ej. `18:35:10`). Esta estampa viaja codificada dentro del paquete.
     - Al llegar al teléfono del receptor (incluso horas después a través de una mula), la aplicación de Meshtastic lee esa estampa original de creación y muestra en el chat: *"18:35"*. De este modo, el rescatista sabe **a qué hora ocurrió la emergencia o se redactó el auxilio originalmente**.
  2. **La marca de tiempo en la pantalla OLED (`MessageStore::assignTimestamp`):**
     - En el firmware de la placa Heltec V3 ([MessageStore.cpp:69](file:///c:/Users/haunting/Documents/Codes/trabajo-titulo/firmware/src/MessageStore.cpp#L69)), cuando un mensaje es recibido físicamente por la radio, se le asigna la estampa local del momento de llegada.
     - **¿Por qué muestra "hace X segundos / minutos" en vez de la hora en el texto?**
       Por una restricción física de la pantalla: el display OLED es diminuto (0.96 pulgadas, 128x64 píxeles). En la cabecera del mensaje solo caben unos 15 a 20 caracteres para el nombre del remitente y el canal.
       En [MessageRenderer.cpp:502](file:///c:/Users/haunting/Documents/Codes/trabajo-titulo/firmware/src/graphics/draw/MessageRenderer.cpp#L502), el firmware convierte la diferencia de tiempo a un formato compacto relativo (`5s`, `1m`, `2h`) para que el rescatista sepa de un vistazo **hace cuánto tiempo entró ese mensaje a la placa**.
     - **¿Dónde ver la hora local completa en el microcontrolador?**
       Pulsando el botón de usuario (User Button) de la Heltec V3 para cambiar de pestaña en la pantalla OLED hasta llegar a la pantalla de **Reloj Digital (Digital Clock Frame)**, donde se muestra en números grandes la hora chilena local exacta (`18:37:43`) gracias a la sincronización de zona horaria que configuramos en el firmware.

### 4.7. Protocolo Bidireccional DTN (Two-Way ACK Reverse Mule)
- **Pregunta:** ¿Cómo viaja el ACK de confirmación de regreso al emisor original en una red fragmentada donde no hay enlace directo?
- **Diseño e Implementación:**
  1. **Captura Asíncrona del ACK en la Mula:**
     Cuando la mula $B$ entrega el mensaje al destinatario $C$, este emite un paquete `meshtastic_PortNum_ROUTING_APP` cuyo `request_id` corresponde al ID del mensaje recibido.
     - En `FloodingRouter::sniffReceived`, la mula invoca de inmediato `dtnModule->finalizeCustody(request_id)`, borrando el mensaje original de su Flash (finalizando formalmente la custodia según el RFC 5050).
     - Al mismo tiempo, en `DTNModule::wantPacket`, la mula intercepta este paquete ACK dirigido al emisor original $A$ (`to != my_node_num`) y lo almacena en su LittleFS como un nuevo paquete persistente en cola.
  2. **Transporte de Retorno (Mula Inversa):**
     Cuando la mula $B$ regresa al campamento base o entra en rango de cobertura del nodo emisor $A$:
     - El descubrimiento pasivo rápido (~5s) detecta la presencia de $A$ y despierta el hilo FreeRTOS de DTN.
     - La mula despacha el paquete ACK directamente a $A$ mediante `dispatchPacket`.
     - **Regla anti-tormentas:** Al despachar el ACK, el firmware fuerza `p->want_ack = false`, evitando que el ACK exija confirmación recursiva.
     - Una vez transmitido el ACK al emisor, la mula borra el archivo de su memoria Flash (`finalizeCustody(msg.id)`).
  3. **Actualización en la App del Emisor:**
     Al recibir el paquete ACK, el nodo $A$ detiene sus retransmisiones y notifica a la aplicación móvil Meshtastic por Bluetooth, cambiando el indicador visual del mensaje de *"Relayed, not confirmed"* a **"Delivered" (Checkmark de entrega final)**.

### 4.8. Política de Capacidad Flash FIFO (Drop Oldest) vs Temporizadores RTC
- **Pregunta:** ¿Por qué se utiliza una política FIFO (`MAX_STORED_PACKETS = 200`) en lugar de un temporizador de reloj de calendario (RTC) para purgar paquetes viejos?
- **Justificación de Ingeniería:**
  1. **Independencia de Relojes de Red en Desastres:**
     En una catástrofe, los microcontroladores autónomos pueden operar sin conexión a teléfonos ni GPS. Al encenderse, su reloj interno arranca en `00:00:00` (tiempo de uptime relativo). Un temporizador basado en fechas de calendario (ej. 24 horas reloj de pared) es volátil y se reinicia cada vez que se cambia la batería de la placa.
  2. **Garantía Estricta de No Saturación Flash:**
     Fijando una cota superior segura (`MAX_STORED_PACKETS = 200`), la partición LittleFS de 1.5MB nunca corre riesgo de saturarse o corromperse.
  3. **Prioridad a Información Crítica Reciente:**
     Si la cola se llena, la política FIFO descarta automáticamente el paquete más antiguo (`stored_index.front()`), garantizando que los nuevos reportes de rescate o alertas de emergencia siempre encuentren espacio disponible en memoria Flash.

### 4.9. Particionamiento de Flash: ¿Por qué los paquetes comparten LittleFS y no tienen una partición física separada?
- **Pregunta:** ¿No se supone que tenemos un espacio en memoria definido exclusivamente para los paquetes? ¿Por qué podrían llegar a llenar la Flash si no ponemos límite?
- **Estructura Física del Chip de Flash (8 MB):**
  En la placa Heltec WiFi LoRa 32 V3, el chip de memoria Flash SPI de 8 MB está dividido por hardware en las siguientes particiones fijas (`partition-table-8MB.csv`):
  1. `nvs` (20 KB): Parámetros de bajo nivel de Espressif (calibración RF, WiFi).
  2. `otadata` (8 KB): Punteros de arranque de actualización de firmware.
  3. `app0` y `app1` (3.2 MB cada una): Espacio para el código ejecutable C++ compilado del firmware.
  4. `spiffs` / `LittleFS` (**1.5 MB = 1.536 KB**): El sistema de archivos montado en `/`.
- **¿Cómo funciona el almacenamiento de paquetes DTN?**
  - **No existe una sub-partición física de hardware para DTN:** Crear una partición física fija en la tabla de particiones sería rígido e ineficiente (e.g., asignar estáticamente 500 KB que no se pueden usar para nada más y requerir un segundo manejador de montaje de disco).
  - En su lugar, el módulo DTN utiliza el sistema de archivos unificado `LittleFS` (`FSCom`), operando exactamente como una carpeta o directorio en un disco compartido.
  - **Archivos que coexisten en la misma partición de 1.5 MB:**
    - La base de datos de nodos conocidos (`nodedb.proto` / `/db.proto`).
    - Archivos de preferencias y configuración del radio.
    - Recursos estáticos del servidor web embebido.
    - Los paquetes DTN persistentes (`/dtn_s3_X_Y.bin`).
- **Por qué el límite FIFO es el que crea la "cuota virtual segura":**
  - Al ser un sistema de archivos compartido, si entraran miles de mensajes sin control, los archivos `.bin` podrían consumir todo el espacio libre de 1.5 MB, dejando en cero a `nodedb.proto`.
  - Al fijar la política FIFO en `MAX_STORED_PACKETS = 200`, el módulo DTN se autoimpone un **techo virtual máximo de ~150 a 200 KB** (un $10\%$ a $13\%$ de la partición).
  - De esta forma, se garantiza por diseño de software que el restante **$87\%$ de la Flash permanezca permanentemente disponible e intocable** para Meshtastic y para los algoritmos de nivelación de desgaste (*wear-leveling*).

### 4.10. Vista en Pantalla OLED del Módulo DTN (`wantUIFrame` y `drawFrame`)
- **Pregunta:** ¿Cómo se integra la vista de estado DTN en la pantalla OLED de la placa Heltec V3 sin romper o alterar las pantallas nativas de Meshtastic?
- **Mecanismo Dinámico del Framework Meshtastic:**
  - El sistema de pantallas de Meshtastic (`Screen.cpp`) maneja un carrusel dinámico de vistas a través del patrón `MeshModule`.
  - Al inicializar el gestor de gráficos (`Screen::setFrames()`), el firmware consulta `MeshModule::GetMeshModulesWithUIFrames()`. Cada módulo con pantalla propia implementa:
    - `wantUIFrame()`: Devuelve `true` si el módulo está listo y activo para desplegar interfaz.
    - `drawFrame(display, state, x, y)`: Función callback de dibujo directo sobre el búfer gráfico.
  - Al presionar el botón de usuario (*User Button*) en la Heltec V3, el microcontrolador cicla secuencialmente entre todas las pantallas activas (información de nodo, lista de pares, compás GPS si existe, métricas de sistema) y añade de forma fluida el marco del módulo DTN con su respectivo icono indicador (`icon_module`).
- **Información Desplegada en la Pantalla OLED (128x64 px):**
  1. **Encabezado Estándar (`graphics::drawCommonHeader`):** Título `"Custodia DTN"` centrado junto al nivel de batería y reloj RTC.
  2. **Línea 1 (`En Flash: X / 200`):** Muestra en tiempo real la cantidad de paquetes críticos custodiados actualmente en el sistema de archivos LittleFS frente al límite de seguridad FIFO.
  3. **Línea 2 (`Vecinos activos: Y`):** Cantidad de nodos vivos escuchados por radio en la ventana de oportunidad actual (45 segundos).
  4. **Línea 3 (`Cota Spray (L): 5`):** Cota máxima de réplicas configurada para el algoritmo *Spray and Wait*.
  5. **Línea 4 (`Estado: En espera` / `Estado: Custodiando`):** Indicador visual inmediato del estado operativo del nodo.
  6. **Pie Estándar (`graphics::drawCommonFooter`):** Puntos de paginación e iconos de navegación.
