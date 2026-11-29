#include "bridgecontrollerselection.h"
#include <cstdio>
#define CHECK(c) do { if(!(c)) { std::fprintf(stderr, "Failed at line %d\n", __LINE__); return 1; } } while(0)
int main()
{
    QList<BridgeControllerDevice> devices{{8, "xbox"}, {2, "dual"}, {7, "xbox"}};
    CHECK(SelectBridgeController(devices, "xbox", -1) == 7);
    CHECK(SelectBridgeController(devices, "xbox", 8) == 8);
    CHECK(SelectBridgeController(devices, "", -1) == 2);
    CHECK(SelectBridgeController(devices, "missing", -1) == -1);
    CHECK(SelectBridgeController({}, "xbox", 8) == -1);
    CHECK(SelectBridgeController({{2, "dual"}}, "xbox", 8) == -1);
    CHECK(SelectBridgeController({{20, "xbox"}}, "xbox", 8) == 20);
    CHECK(SelectBridgeController({{1, "xbox"}, {20, "xbox"}}, "xbox", 20) == 20);
    return 0;
}
