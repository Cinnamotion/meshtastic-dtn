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
    LOG_INFO("Init DTN Module (Sprint 3: Spray and Wait & Passive Discovery)");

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
        if (strncmp(file.file_name, "/dtn_", 5) == 0 || strncmp(file.file_name, "dtn_", 4) == 0) {
            uint32_t id = 0;
            unsigned int spray_count = 0;
            int parsed = sscanf(file.file_name, "/dtn_%u_%u.bin", &id, &spray_count);
            if (parsed != 2) parsed = sscanf(file.file_name, "dtn_%u_%u.bin", &id, &spray_count);

            if (parsed != 2) {
                // Compatibilidad con formato de Sprint 2 sin contador
                parsed = sscanf(file.file_name, "/dtn_%u.bin", &id);
                if (parsed != 1) parsed = sscanf(file.file_name, "dtn_%u.bin", &id);
                if (parsed == 1) spray_count = 0;
            }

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

bool DTNModule::isValidNeighbor(const meshtastic_NodeInfoLite *node) const
{
    if (!node || node->num == 0 || node->num == myNodeInfo.my_node_num) {
        return false;
    }
    if (node->is_ignored) {
        return false;
    }
    if (node->via_mqtt) {
        return false; // Solo contactos de radio LoRa directa (OE3)
    }
    if (node->has_hops_away && node->hops_away > 0) {
        return false; // Solo nodos adyacentes a 0 saltos
    }
    if (sinceLastSeen(node) > CONTACT_MAX_AGE_SECS) {
        return false; // Contacto fuera de la ventana activa de 120 segundos
    }
    return true;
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
    snprintf(filename, sizeof(filename), "/dtn_%u_%u.bin", msg.id, msg.spray_count);
    if (!FSCom.exists(filename)) {
        snprintf(filename, sizeof(filename), "/dtn_%u.bin", msg.id);
        if (!FSCom.exists(filename)) {
            LOG_WARN("DTN: Archivo para paquete %u no existe en Flash", msg.id);
            return false;
        }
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
    service->sendToMesh(p, RX_SRC_LOCAL, false);

    last_tx_ms = millis();
    msg.relayed_nodes.push_back(targetNode);

    if (isDestination && msg.to != NODENUM_BROADCAST) {
        LOG_INFO("DTN: Entrega directa completada para paquete %u. Custodia finalizada.", msg.id);
        FSCom.remove(filename);
        return true;
    }

    msg.spray_count++;
    char new_filename[32];
    snprintf(new_filename, sizeof(new_filename), "/dtn_%u_%u.bin", msg.id, msg.spray_count);
    renameFile(filename, new_filename);

    if (msg.spray_count >= SPRAY_LIMIT) {
        LOG_INFO("DTN: Paquete %u alcanzo cota Spray (%u/%u). Entrando en fase WAIT.",
                 msg.id, msg.spray_count, SPRAY_LIMIT);
    }

    return true;
}

int32_t DTNModule::runOnce()
{
    if (!is_ready) return disable();

    if (stored_index.empty() || !nodeDB || !nodeDB->meshNodes) {
        return 5000;
    }

    // Rate limiting para no saturar el canal de radio LoRa (RF-06)
    if (Throttle::isWithinTimespanMs(last_tx_ms, MIN_TX_INTERVAL_MS)) {
        uint32_t elapsed = millis() - last_tx_ms;
        return (elapsed < MIN_TX_INTERVAL_MS) ? (MIN_TX_INTERVAL_MS - elapsed) : 100;
    }

    for (auto it = stored_index.begin(); it != stored_index.end(); ) {
        // Prioridad 1: Destinatario directo en rango (Fase Wait completada)
        if (it->to != NODENUM_BROADCAST) {
            meshtastic_NodeInfoLite *dest = nodeDB->getMeshNode(it->to);
            if (dest && isValidNeighbor(dest)) {
                if (dispatchPacket(*it, it->to, true)) {
                    it = stored_index.erase(it);
                    return MIN_TX_INTERVAL_MS;
                }
            }
        }

        // Prioridad 2: Difusión controlada Spray a nodos vecinos no visitados
        if (it->spray_count < SPRAY_LIMIT) {
            bool dispatched = false;
            for (const auto &node : *(nodeDB->meshNodes)) {
                if (!isValidNeighbor(&node)) continue;
                if (node.num == it->to) continue; // Destino ya evaluado

                if (!alreadyRelayedTo(*it, node.num)) {
                    if (dispatchPacket(*it, node.num, false)) {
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

    switch (p->decoded.portnum) {
        case meshtastic_PortNum_TEXT_MESSAGE_APP:
            return true;
        default:
            return false;
    }
}

ProcessMessage DTNModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    if (!is_ready) return ProcessMessage::CONTINUE;

    if (isPacketStored(mp.id)) {
        return ProcessMessage::CONTINUE;
    }

    char filename[32];
    snprintf(filename, sizeof(filename), "/dtn_%u_0.bin", mp.id);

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
    if (mp.from != 0) {
        entry.relayed_nodes.push_back(mp.from);
    }
    stored_index.push_back(entry);

    LOG_INFO("DTN: Paquete critico %u retenido en LittleFS (%d bytes). En cola: %u",
             mp.id, stream.bytes_written, stored_index.size());

    setIntervalFromNow(500);

    return ProcessMessage::CONTINUE;
}

#endif // ENABLE_DTN_MODULE
