#pragma once
#include "concurrency/OSThread.h"
#include "mesh/MeshModule.h"
#include "mesh/NodeDB.h"
#include "FSCommon.h"
#include "Observer.h"
#include <vector>

struct DTNMessageIndex {
    uint32_t id;
    uint32_t to;
    uint8_t spray_count;
};

class DTNModule : private concurrency::OSThread, public MeshModule, public Observer<const meshtastic::NodeStatus *>
{
    bool is_ready = false;
    int last_online_count = 0;
    std::vector<DTNMessageIndex> stored_index;

    // Load initial index from LittleFS on boot
    void loadIndexFromFlash();

  public:
    DTNModule();
    virtual ~DTNModule();

    // Async thread loop for DTN logic
    virtual int32_t runOnce() override;

    // MeshModule overrides for intercepting packets
    virtual bool wantPacket(const meshtastic_MeshPacket *p) override;
    virtual ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;

    // Observer override for NodeDB discovery events
    virtual int onNotify(const meshtastic::NodeStatus *status) override;
};

extern DTNModule *dtnModule;
