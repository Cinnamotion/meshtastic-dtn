#pragma once
#include "concurrency/OSThread.h"
#include "mesh/MeshModule.h"
#include "mesh/NodeDB.h"
#include "FSCommon.h"
#include "Observer.h"
#include "configuration.h"
#include <vector>

// Estructura en RAM para indexar los mensajes retenidos en LittleFS
struct DTNMessageIndex {
    uint32_t id;                        // ID único del paquete
    uint32_t to;                        // Destinatario (0xFFFFFFFF para broadcast / nodo específico)
    uint8_t spray_count;                // Cantidad de réplicas distribuidas (0 a L)
    uint32_t last_dispatch_ms = 0;      // Última vez que se despachó intento por radio
    uint32_t stored_at_ms = 0;          // Momento local (millis) en que el paquete ingresó a Flash
    std::vector<uint32_t> relayed_nodes;// Historial de nodos a los que ya se entregó copia
};

struct NeighborContact {
    uint32_t nodeNum;
    uint32_t last_seen_ms;
};

class DTNModule : private concurrency::OSThread, public MeshModule, public Observer<const meshtastic::NodeStatus *>
{
    bool is_ready = false;
    uint32_t last_tx_ms = 0;            // Marca de tiempo de la última transmisión LoRa
    std::vector<DTNMessageIndex> stored_index;
    std::vector<NeighborContact> active_neighbors; // Vecinos vivos detectados por radio en esta sesión

    // Parámetros algorítmicos DTN
    static constexpr uint8_t SPRAY_LIMIT = 5;               // Cota máxima L de réplicas en Spray and Wait (OE2)
    static constexpr uint32_t CONTACT_MAX_AGE_SECS = 45;    // Ventana de contacto activo en vivo (45 seg)
    static constexpr uint32_t MIN_TX_INTERVAL_MS = 2500;    // Pausa mínima entre envíos LoRa para no saturar el canal (RF-06)
    static constexpr size_t MAX_STORED_PACKETS = 200;       // Límite FIFO de seguridad para memoria Flash LittleFS

    // Carga inicial y reconstrucción desde Flash tras arranque
    void loadIndexFromFlash();

    // Verificaciones y contactos en vivo
    bool isPacketStored(uint32_t id) const;
    void updateNeighborContact(uint32_t nodeNum);
    bool isValidNeighbor(uint32_t nodeNum, uint32_t minSeenMs = 0) const;
    bool alreadyRelayedTo(const DTNMessageIndex &msg, uint32_t nodeNum) const;

    // Despacho de paquete por radio LoRa
    bool dispatchPacket(DTNMessageIndex &msg, uint32_t targetNode, bool isDestination);

  public:
    DTNModule();
    virtual ~DTNModule();

    // Finalización formal de custodia tras recibir confirmación ACK del receptor final (RFC 5050)
    bool finalizeCustody(uint32_t packetId, uint32_t fromNode = 0);

    // Ciclo del hilo cooperativo FreeRTOS (RNF-05)
    virtual int32_t runOnce() override;

    // Intercepción selectiva de paquetes críticos (RF-01, RNF-03)
    virtual bool wantPacket(const meshtastic_MeshPacket *p) override;
    virtual ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;

    // Escucha pasiva de cambios en la tabla NodeDB nativa (OE3 / RF-03)
    virtual int onNotify(const meshtastic::NodeStatus *status) override;

    bool isReady() const { return is_ready; }

#if HAS_SCREEN
    virtual bool wantUIFrame() override { return false; } // Se renderiza de forma prioritaria tras mensajes en Screen.cpp
    virtual void drawFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y) override;
    static void drawDTNFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y);
#endif
};

extern DTNModule *dtnModule;
