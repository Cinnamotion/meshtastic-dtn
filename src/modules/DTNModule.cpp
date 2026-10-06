#include "DTNModule.h"
#include <pb_encode.h>
#include <pb_decode.h>
#include "mesh/generated/meshtastic/mesh.pb.h"
#include "FSCommon.h"
#include "mesh/MeshService.h"

#ifdef ENABLE_DTN_MODULE

DTNModule *dtnModule;

DTNModule::DTNModule()
    : concurrency::OSThread("DTNModule"), MeshModule("DTNModule")
{
    isPromiscuous = true;
    LOG_INFO("Init DTN Module");
    
    // Suscribirse a los cambios en los nodos (Descubrimiento pasivo)
    observe(&nodeDB->newStatus);

    // Test LittleFS access
    if (FSBegin()) {
        LOG_INFO("DTN: LittleFS initialized correctly. DTN is ready.");
        is_ready = true;
        loadIndexFromFlash();
    } else {
        LOG_ERROR("DTN: Failed to initialize LittleFS. Disabling DTN.");
    }
}

void DTNModule::loadIndexFromFlash()
{
    LOG_INFO("DTN: Cargando indice de mensajes desde la Flash...");
    stored_index.clear();

    bool wasLimited = false;
    // getFiles from root, max 4096 files
    auto files = getFiles("/", 1, 4096, &wasLimited);
    
    for (const auto& file : files) {
        if (strncmp(file.file_name, "/dtn_", 5) == 0 || strncmp(file.file_name, "dtn_", 4) == 0) {
            
            uint32_t id = 0;
            unsigned int spray_count = 0;
            int parsed = sscanf(file.file_name, "/dtn_%u_%u.bin", &id, &spray_count);
            if (parsed != 2) parsed = sscanf(file.file_name, "dtn_%u_%u.bin", &id, &spray_count);
            
            if (parsed != 2) {
                // Compatibilidad con formato antiguo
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
                            stored_index.push_back({mp.id, mp.to, (uint8_t)spray_count});
                        } else {
                            LOG_WARN("DTN: Error decodificando %s", file.file_name);
                        }
                    }
                }
            }
        }
    }
    LOG_INFO("DTN: Indice cargado con %u mensajes.", stored_index.size());
}

DTNModule::~DTNModule() {}

int32_t DTNModule::runOnce()
{
    if (!is_ready) return disable(); // Stop thread if FS failed

    if (!nodeDB || !nodeDB->meshNodes) return 10000;

    bool contact_available = false;
    // Buscar si hay algún nodo reciente
    for (const auto& node : *(nodeDB->meshNodes)) {
        if (node.num == myNodeInfo.my_node_num) continue;
        
        // Si el nodo fue visto en los últimos 2 minutos
        if (sinceLastSeen(&node) < 120) {
            contact_available = true;
            break;
        }
    }

    if (contact_available && !stored_index.empty()) {
        LOG_INFO("DTN: Nodo cercano detectado. Revisando %u mensajes retenidos...", stored_index.size());
        
        for (auto it = stored_index.begin(); it != stored_index.end(); ) {
            char filename[32];
            snprintf(filename, sizeof(filename), "/dtn_%u_%u.bin", it->id, it->spray_count);
            if (!FSCom.exists(filename)) {
                snprintf(filename, sizeof(filename), "/dtn_%u.bin", it->id);
            }
            
            File f = FSCom.open(filename, FILE_O_READ);
            if (f) {
                uint8_t buffer[meshtastic_MeshPacket_size];
                size_t read_bytes = f.read(buffer, sizeof(buffer));
                f.close();

                if (read_bytes > 0) {
                    meshtastic_MeshPacket decoded = meshtastic_MeshPacket_init_zero;
                    pb_istream_t stream = pb_istream_from_buffer(buffer, read_bytes);
                    if (pb_decode(&stream, meshtastic_MeshPacket_fields, &decoded)) {
                        LOG_INFO("DTN: Reinyectando paquete %u (Spray %u/5)", decoded.id, it->spray_count + 1);
                        
                        meshtastic_MeshPacket *p = packetPool.allocZeroed();
                        *p = decoded;
                        
                        // Enviar el paquete a la red real (Service se encarga de enrutarlo y liberarlo)
                        service->sendToMesh(p, RX_SRC_LOCAL, false);
                        
                        // Logica de Spray: Incrementar contador
                        it->spray_count++;
                        if (it->spray_count >= 5) {
                            LOG_INFO("DTN: Limite de Spray (5) alcanzado para paquete %u. Eliminando de la memoria Flash.", decoded.id);
                            FSCom.remove(filename);
                            it = stored_index.erase(it);
                            continue; // Saltar el incremento manual del iterador
                        } else {
                            char new_filename[32];
                            snprintf(new_filename, sizeof(new_filename), "/dtn_%u_%u.bin", it->id, it->spray_count);
                            renameFile(filename, new_filename);
                            ++it;
                            continue;
                        }
                    }
                }
                // Si la decodificación falla, borrar archivo corrupto
                FSCom.remove(filename);
            }
            // Remover del índice si el archivo no existía o estaba corrupto
            it = stored_index.erase(it);
        }
    }

    // Volver a dormir
    return 10000;
}

int DTNModule::onNotify(const meshtastic::NodeStatus *status)
{
    if (!status || !is_ready) return 0;
    
    int current_online = status->getNumOnline();
    LOG_INFO("DTN: Cambio detectado en NodeDB. Nodos Online: %d, Total Nodos: %d", 
             current_online, status->getNumTotal());
    
    // Solo despertar si detectamos un NODO NUEVO conectándose (incremento de nodos online)
    if (current_online > last_online_count && current_online > 1) {
        LOG_INFO("DTN: ¡Encuentro detectado! Nuevo nodo en el area. Iniciando Spray...");
        this->setIntervalFromNow(10);
    }
    
    last_online_count = current_online;
    return 0;
}

bool DTNModule::wantPacket(const meshtastic_MeshPacket *p)
{
    // Intercept only text and telemetry packets as per proposal
    switch (p->decoded.portnum) {
        case meshtastic_PortNum_TEXT_MESSAGE_APP:
        case meshtastic_PortNum_TELEMETRY_APP:
            return true;
        default:
            return false;
    }
}

ProcessMessage DTNModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    // Solo interceptar paquetes que no van dirigidos a nosotros (son para enrutamiento)
    // O si son locales y no pueden ser enviados.
    // Para la prueba de concepto, guardaremos todos los paquetes de texto/telemetría válidos
    
    // Crear un nombre de archivo único basado en el ID del paquete con contador 0
    char filename[32];
    snprintf(filename, sizeof(filename), "/dtn_%u_0.bin", mp.id);

    // Si ya existe (con contador 0 o más), evitamos sobrescribir la misma carga útil
    char old_filename[32];
    snprintf(old_filename, sizeof(old_filename), "/dtn_%u.bin", mp.id);
    if (FSCom.exists(filename) || FSCom.exists(old_filename)) {
        return ProcessMessage::CONTINUE;
    }

    // Preparar el buffer de serialización
    uint8_t buffer[meshtastic_MeshPacket_size];
    pb_ostream_t stream = pb_ostream_from_buffer(buffer, sizeof(buffer));

    // Serializar el paquete
    bool status = pb_encode(&stream, meshtastic_MeshPacket_fields, &mp);
    if (!status) {
        LOG_ERROR("DTN: Error serializando paquete %u: %s", mp.id, PB_GET_ERROR(&stream));
        return ProcessMessage::CONTINUE;
    }

    // Guardar físicamente en LittleFS
    File file = FSCom.open(filename, FILE_O_WRITE);
    if (!file) {
        LOG_ERROR("DTN: Error abriendo archivo %s para escritura", filename);
        return ProcessMessage::CONTINUE;
    }

    file.write(buffer, stream.bytes_written);
    file.close();
    
    // Añadir al indice en RAM
    stored_index.push_back({mp.id, mp.to, 0});

    LOG_INFO("DTN: Paquete %u guardado en LittleFS (%d bytes). Total indexados: %u", mp.id, stream.bytes_written, stored_index.size());

    return ProcessMessage::CONTINUE;
}

#endif // ENABLE_DTN_MODULE
