#include "DTNModule.h"
#include <pb_encode.h>
#include <pb_decode.h>
#include "mesh/generated/meshtastic/mesh.pb.h"
#include "FSCommon.h"
#include "mesh/MeshService.h"
#include "mesh/Throttle.h"

#ifdef ENABLE_DTN_MODULE

DTNModule *dtnModule;

DTNModule::DTNModule()
    : concurrency::OSThread("DTNModule"), MeshModule("DTNModule")
{
    isPromiscuous = true;
    loopbackOk = false;  // No re-capturar paquetes que el propio DTN despacha internamente
    encryptedOk = true;  // Permite capturar DMs privados con PKI dirigidos a terceros
    LOG_INFO("Init DTN Module (Spray and Wait & Passive Discovery)");

    // Suscripción al patrón Observer para escuchar cambios en NodeDB
    observe(&nodeDB->newStatus);

    // Inicialización del sistema de archivos LittleFS
    if (FSBegin()) {
        LOG_INFO("DTN: LittleFS inicializado correctamente.");
        is_ready = true;
        loadIndexFromFlash();
    } else {
        LOG_ERROR("DTN: Error inicializando LittleFS. Modulo deshabilitado.");
    }
}

DTNModule::~DTNModule() {}

void DTNModule::loadIndexFromFlash()
{
    LOG_INFO("DTN: Cargando indice de mensajes retenidos desde Flash...");
    stored_index.clear();

    bool wasLimited = false;
    auto files = getFiles("/", 1, 4096, &wasLimited);

    for (const auto &file : files) {
        // Purgar archivos residuales antiguos de versiones previas (sin prefijo s3)
        if ((strncmp(file.file_name, "/dtn_", 5) == 0 && strncmp(file.file_name, "/dtn_s3_", 8) != 0) ||
            (strncmp(file.file_name, "dtn_", 4) == 0 && strncmp(file.file_name, "dtn_s3_", 7) != 0)) {
            LOG_INFO("DTN: Purgando mensaje residual de pruebas previas: %s", file.file_name);
            FSCom.remove(file.file_name);
            continue;
        }

        if (strncmp(file.file_name, "/dtn_s3_", 8) == 0 || strncmp(file.file_name, "dtn_s3_", 7) == 0) {
            uint32_t id = 0;
            unsigned int spray_count = 0;
            int parsed = sscanf(file.file_name, "/dtn_s3_%u_%u.bin", &id, &spray_count);
            if (parsed != 2) parsed = sscanf(file.file_name, "dtn_s3_%u_%u.bin", &id, &spray_count);

            if (parsed > 0) {
                File f = FSCom.open(file.file_name, FILE_O_READ);
                if (f) {
                    uint8_t buffer[meshtastic_MeshPacket_size];
                    size_t read_bytes = f.read(buffer, sizeof(buffer));
                    f.close();

                    if (read_bytes > 0) {
                        meshtastic_MeshPacket mp = meshtastic_MeshPacket_init_zero;
                        pb_istream_t stream = pb_istream_from_buffer(buffer, read_bytes);
                        if (pb_decode(&stream, meshtastic_MeshPacket_fields, &mp)) {
                            if ((isFromUs(&mp) || mp.from == myNodeInfo.my_node_num) &&
                                mp.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
                                mp.decoded.portnum == meshtastic_PortNum_ROUTING_APP) {
                                LOG_INFO("DTN: Purgando ACK propio residual: %s", file.file_name);
                                FSCom.remove(file.file_name);
                                continue;
                            }
                            DTNMessageIndex entry;
                            entry.id = mp.id;
                            entry.to = mp.to;
                            entry.spray_count = (uint8_t)spray_count;
                            if (mp.from != 0) {
                                entry.relayed_nodes.push_back(mp.from);
                            }
                            stored_index.push_back(entry);
                        } else {
                            LOG_WARN("DTN: Archivo corrupto %s, descartando", file.file_name);
                            FSCom.remove(file.file_name);
                        }
                    }
                }
            }
        }
    }
    LOG_INFO("DTN: Indice cargado con %u mensajes retenidos.", stored_index.size());
}

bool DTNModule::isPacketStored(uint32_t id) const
{
    for (const auto &item : stored_index) {
        if (item.id == id) return true;
    }
    return false;
}

void DTNModule::updateNeighborContact(uint32_t nodeNum)
{
    if (nodeNum == 0 || nodeNum == myNodeInfo.my_node_num || nodeNum == NODENUM_BROADCAST) return;

    uint32_t now = millis();
    bool isNew = true;
    for (auto &c : active_neighbors) {
        if (c.nodeNum == nodeNum) {
            c.last_seen_ms = now;
            isNew = false;
            break;
        }
    }
    if (isNew) {
        active_neighbors.push_back({nodeNum, now});
        LOG_INFO("DTN: ¡Contacto vivo por radio detectado!: nodo 0x%x (Vecinos activos: %u)",
                 nodeNum, active_neighbors.size());
    }
    // Despertar inmediatamente el hilo de despacho DTN ante cualquier contacto o renovacion
    setIntervalFromNow(100);
}

bool DTNModule::isValidNeighbor(uint32_t nodeNum, uint32_t minSeenMs) const
{
    if (nodeNum == 0 || nodeNum == myNodeInfo.my_node_num || nodeNum == NODENUM_BROADCAST) {
        return false;
    }

    uint32_t now = millis();
    for (const auto &c : active_neighbors) {
        if (c.nodeNum == nodeNum) {
            if (now >= c.last_seen_ms && (now - c.last_seen_ms) <= (CONTACT_MAX_AGE_SECS * 1000)) {
                if (c.last_seen_ms >= minSeenMs) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool DTNModule::alreadyRelayedTo(const DTNMessageIndex &msg, uint32_t nodeNum) const
{
    for (uint32_t n : msg.relayed_nodes) {
        if (n == nodeNum) return true;
    }
    return false;
}

bool DTNModule::dispatchPacket(DTNMessageIndex &msg, uint32_t targetNode, bool isDestination)
{
    char filename[32];
    snprintf(filename, sizeof(filename), "/dtn_s3_%u_%u.bin", msg.id, msg.spray_count);
    if (!FSCom.exists(filename)) {
        LOG_WARN("DTN: Archivo %s no existe en Flash", filename);
        return false;
    }

    File f = FSCom.open(filename, FILE_O_READ);
    if (!f) {
        LOG_ERROR("DTN: Error abriendo %s", filename);
        return false;
    }

    uint8_t buffer[meshtastic_MeshPacket_size];
    size_t read_bytes = f.read(buffer, sizeof(buffer));
    f.close();

    if (read_bytes == 0) {
        LOG_ERROR("DTN: Archivo vacio %s", filename);
        FSCom.remove(filename);
        return false;
    }

    meshtastic_MeshPacket decoded = meshtastic_MeshPacket_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(buffer, read_bytes);
    if (!pb_decode(&stream, meshtastic_MeshPacket_fields, &decoded)) {
        LOG_ERROR("DTN: Fallo decodificacion Nanopb paquete %u", msg.id);
        FSCom.remove(filename);
        return false;
    }

    LOG_INFO("DTN: Despachando paquete %u hacia nodo 0x%x (%s - Spray %u/%u)",
             decoded.id, targetNode, isDestination ? "Destino Final" : "Relevo Spray",
             msg.spray_count + 1, SPRAY_LIMIT);

    meshtastic_MeshPacket *p = packetPool.allocZeroed();
    *p = decoded;
    if (decoded.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
        decoded.decoded.portnum == meshtastic_PortNum_ROUTING_APP) {
        p->want_ack = false;
    } else {
        p->want_ack = true;
    }
    if (p->hop_limit < 1) {
        p->hop_limit = 1;
    }
    service->sendToMesh(p, RX_SRC_LOCAL, false);

    last_tx_ms = millis();
    msg.last_dispatch_ms = millis();
    msg.relayed_nodes.push_back(targetNode);

    if (isDestination && msg.to != NODENUM_BROADCAST) {
        // Si el paquete a entregar es una confirmacion ACK (ROUTING_APP), no requiere ACK de vuelta: la entrega ya se efectuo al emisor original
        if (decoded.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
            decoded.decoded.portnum == meshtastic_PortNum_ROUTING_APP) {
            LOG_INFO("DTN: [Reverse Mule] ACK %u entregado al emisor original 0x%x. Finalizando custodia.", msg.id, targetNode);
            finalizeCustody(msg.id);
            return true;
        }
        LOG_INFO("DTN: Intento de entrega directa enviado para paquete %u. Esperando ACK para finalizar custodia.", msg.id);
        return true;
    }

    msg.spray_count++;
    char new_filename[32];
    snprintf(new_filename, sizeof(new_filename), "/dtn_s3_%u_%u.bin", msg.id, msg.spray_count);
    renameFile(filename, new_filename);

    if (msg.spray_count >= SPRAY_LIMIT) {
        LOG_INFO("DTN: Paquete %u alcanzo cota Spray (%u/%u). Entrando en fase WAIT.",
                 msg.id, msg.spray_count, SPRAY_LIMIT);
    }

    return true;
}

bool DTNModule::finalizeCustody(uint32_t packetId, uint32_t fromNode)
{
    if (packetId == 0) return false;

    for (auto it = stored_index.begin(); it != stored_index.end(); ++it) {
        if (it->id == packetId) {
            // En Spray and Wait, solo el destinatario final puede liberar la custodia (no un relevo intermedio)
            if (it->to != NODENUM_BROADCAST && fromNode != 0 && it->to != fromNode) {
                LOG_INFO("DTN: ACK recibido de 0x%x no es del destino final 0x%x. Se mantiene custodia Spray en Flash.",
                         fromNode, it->to);
                return false;
            }

            char filename[32];
            snprintf(filename, sizeof(filename), "/dtn_s3_%u_%u.bin", it->id, it->spray_count);
            if (FSCom.exists(filename)) {
                FSCom.remove(filename);
            }
            stored_index.erase(it);
            LOG_INFO("DTN: [Custody Finalized] Confirmacion final recibida de 0x%x para paquete %u. Custodia en Flash finalizada.",
                     fromNode, packetId);
            return true;
        }
    }
    return false;
}

int32_t DTNModule::runOnce()
{
    if (!is_ready) return disable();

    if (stored_index.empty()) {
        return 5000;
    }

    // Rate limiting para no saturar el canal de radio LoRa (RF-06)
    if (Throttle::isWithinTimespanMs(last_tx_ms, MIN_TX_INTERVAL_MS)) {
        uint32_t elapsed = millis() - last_tx_ms;
        return (elapsed < MIN_TX_INTERVAL_MS) ? (MIN_TX_INTERVAL_MS - elapsed) : 100;
    }

    for (auto it = stored_index.begin(); it != stored_index.end(); ) {
        // Prioridad 1: Destinatario directo en rango vivo por radio (Fase Wait completada)
        if (it->to != NODENUM_BROADCAST) {
            if (isValidNeighbor(it->to, it->stored_at_ms)) {
                if (it->last_dispatch_ms == 0 || !Throttle::isWithinTimespanMs(it->last_dispatch_ms, 10000)) {
                    if (dispatchPacket(*it, it->to, true)) {
                        return MIN_TX_INTERVAL_MS;
                    }
                }
            }
        }

        // Prioridad 2: Difusión controlada Spray a nodos vecinos vivos no visitados
        if (it->spray_count < SPRAY_LIMIT) {
            bool dispatched = false;
            for (const auto &c : active_neighbors) {
                if (!isValidNeighbor(c.nodeNum)) continue;
                if (c.nodeNum == it->to) continue; // Destino ya evaluado

                if (!alreadyRelayedTo(*it, c.nodeNum)) {
                    if (dispatchPacket(*it, c.nodeNum, false)) {
                        dispatched = true;
                        break;
                    }
                }
            }
            if (dispatched) {
                return MIN_TX_INTERVAL_MS;
            }
        }

        ++it;
    }

    return 5000;
}

int DTNModule::onNotify(const meshtastic::NodeStatus *status)
{
    if (!status || !is_ready) return 0;

    // Reactivar inmediatamente el hilo para evaluar la presencia del nuevo contacto
    setIntervalFromNow(100);
    return 0;
}

bool DTNModule::wantPacket(const meshtastic_MeshPacket *p)
{
    if (!p) return false;

    // Si viene de un nodo remoto real por radio, registrar su presencia viva
    if (p->from != 0 && p->from != myNodeInfo.my_node_num) {
        updateNeighborContact(p->from);
    }

    // 1. Mensajes decodificados de texto
    if (p->which_payload_variant == meshtastic_MeshPacket_decoded_tag) {
        if (p->decoded.portnum == meshtastic_PortNum_TEXT_MESSAGE_APP) {
            return true;
        }
        // Capturar paquetes de confirmación ACK dirigidos a terceros para actuar como Mula de Retorno (Two-Way DTN)
        if (p->decoded.portnum == meshtastic_PortNum_ROUTING_APP && p->decoded.request_id != 0 &&
            !isFromUs(p) && p->to != myNodeInfo.my_node_num && !isBroadcast(p->to)) {
            return true;
        }
        return false;
    }

    // 2. Mensajes cifrados: solo si son mensajes directos a un nodo específico (DMs con PKI), nunca beacons broadcast
    if (p->which_payload_variant == meshtastic_MeshPacket_encrypted_tag) {
        if (!isBroadcast(p->to) && p->to != 0 && p->to != myNodeInfo.my_node_num) {
            return true;
        }
    }

    return false;
}

ProcessMessage DTNModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    if (!is_ready) return ProcessMessage::CONTINUE;

    // Si el mensaje es para nosotros mismos, somos el destino final: no necesitamos retenerlo para reenviar
    if (mp.to == myNodeInfo.my_node_num) {
        // Si recibimos un ACK dirigido a nosotros, somos el emisor original: finalizar custodia en Flash
        if (mp.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
            mp.decoded.portnum == meshtastic_PortNum_ROUTING_APP && mp.decoded.request_id != 0) {
            finalizeCustody(mp.decoded.request_id, mp.from);
        }
        return ProcessMessage::CONTINUE;
    }

    // Si recibimos un ACK dirigido a un tercero, somos Mula de Retorno (Two-Way DTN)
    // 1. Liberar de inmediato la custodia del mensaje de texto original entregado al destinatario
    if (mp.which_payload_variant == meshtastic_MeshPacket_decoded_tag &&
        mp.decoded.portnum == meshtastic_PortNum_ROUTING_APP && mp.decoded.request_id != 0) {
        finalizeCustody(mp.decoded.request_id, mp.from);
    }

    // Ignorar paquetes broadcast que no sean mensajes de texto explícitos (evitar guardar beacons de malla)
    if (isBroadcast(mp.to)) {
        if (mp.which_payload_variant != meshtastic_MeshPacket_decoded_tag ||
            mp.decoded.portnum != meshtastic_PortNum_TEXT_MESSAGE_APP) {
            return ProcessMessage::CONTINUE;
        }
    }

    // Si ya lo tenemos almacenado o es un duplicado, no re-guardar
    if (isPacketStored(mp.id)) {
        return ProcessMessage::CONTINUE;
    }

    // Política FIFO (Drop Oldest): Evitar desbordamiento de memoria Flash
    if (stored_index.size() >= MAX_STORED_PACKETS) {
        auto oldest = stored_index.front();
        char old_filename[32];
        snprintf(old_filename, sizeof(old_filename), "/dtn_s3_%u_%u.bin", oldest.id, oldest.spray_count);
        if (FSCom.exists(old_filename)) {
            FSCom.remove(old_filename);
        }
        stored_index.erase(stored_index.begin());
        LOG_WARN("DTN: Capacidad maxima de paquetes alcanzada (%u). Purgando paquete mas antiguo %u (FIFO)",
                 MAX_STORED_PACKETS, oldest.id);
    }

    char filename[32];
    snprintf(filename, sizeof(filename), "/dtn_s3_%u_0.bin", mp.id);

    uint8_t buffer[meshtastic_MeshPacket_size];
    pb_ostream_t stream = pb_ostream_from_buffer(buffer, sizeof(buffer));

    bool status = pb_encode(&stream, meshtastic_MeshPacket_fields, &mp);
    if (!status) {
        LOG_ERROR("DTN: Error serializando paquete %u: %s", mp.id, PB_GET_ERROR(&stream));
        return ProcessMessage::CONTINUE;
    }

    File file = FSCom.open(filename, FILE_O_WRITE);
    if (!file) {
        LOG_ERROR("DTN: Error abriendo archivo %s para escritura", filename);
        return ProcessMessage::CONTINUE;
    }

    file.write(buffer, stream.bytes_written);
    file.close();

    DTNMessageIndex entry;
    entry.id = mp.id;
    entry.to = mp.to;
    entry.spray_count = 0;
    entry.stored_at_ms = millis();
    if (mp.from != 0) {
        entry.relayed_nodes.push_back(mp.from);
    }
    stored_index.push_back(entry);

    LOG_INFO("DTN: Paquete critico %u retenido en LittleFS (%d bytes). En cola: %u",
             mp.id, stream.bytes_written, stored_index.size());

    setIntervalFromNow(500);

    return ProcessMessage::CONTINUE;
}

#if HAS_SCREEN
#include "graphics/ScreenFonts.h"
#include "graphics/SharedUIDisplay.h"

void DTNModule::drawDTNFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    if (dtnModule) {
        dtnModule->drawFrame(display, state, x, y);
    }
}

void DTNModule::drawFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    display->clear();
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    display->setFont(FONT_SMALL);

    graphics::drawCommonHeader(display, x, y, "Custodia DTN");

    const int *textPos = graphics::getTextPositions(display);
    char buf[40];

    snprintf(buf, sizeof(buf), "En Flash: %u / %u", stored_index.size(), MAX_STORED_PACKETS);
    display->drawString(x + 2, textPos[1], buf);

    size_t activeCount = 0;
    for (const auto &nc : active_neighbors) {
        if (Throttle::isWithinTimespanMs(nc.last_seen_ms, CONTACT_MAX_AGE_SECS * 1000)) {
            activeCount++;
        }
    }
    snprintf(buf, sizeof(buf), "Vecinos activos: %u", activeCount);
    display->drawString(x + 2, textPos[2], buf);

    snprintf(buf, sizeof(buf), "Max. copias: %u", SPRAY_LIMIT);
    display->drawString(x + 2, textPos[3], buf);

    const char *statusStr = stored_index.empty() ? "Estado: En espera" : "Estado: Custodiando";
    display->drawString(x + 2, textPos[4], statusStr);

    graphics::drawCommonFooter(display, x, y);
}
#endif

#endif // ENABLE_DTN_MODULE

