#pragma once
#include <QList>
#include <QString>
struct BridgeControllerDevice { int id; QString guid; };
inline int SelectBridgeController(const QList<BridgeControllerDevice> &devices, const QString &guid, int current)
{
    int selected = -1;
    for(const auto &device : devices)
    {
        if(!guid.isEmpty() && guid != device.guid) continue;
        if(device.id == current) return current;
        if(selected < 0 || device.id < selected) selected = device.id;
    }
    return selected;
}
