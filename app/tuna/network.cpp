#include "network.h"

#ifdef Q_OS_WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>

TunaNetwork TunaNetwork::read(const QString& address)
{
    TunaNetwork network;

    ADDRINFOW hints = {};
    hints.ai_flags = AI_NUMERICHOST;
    ADDRINFOW* found = nullptr;
    if (GetAddrInfoW(reinterpret_cast<const wchar_t*>(address.utf16()), nullptr, &hints, &found) != 0) {
        return network;
    }
    DWORD index = 0;
    const DWORD result = GetBestInterfaceEx(found->ai_addr, &index);
    FreeAddrInfoW(found);
    if (result != NO_ERROR) {
        return network;
    }

    MIB_IF_ROW2 row = {};
    row.InterfaceIndex = index;
    if (GetIfEntry2(&row) != NO_ERROR) {
        return network;
    }
    network.linkMbps = int(qMin<ULONG64>(row.ReceiveLinkSpeed / 1000000, 1000000));
    if (row.Type == IF_TYPE_ETHERNET_CSMACD) {
        network.kind = QStringLiteral("wired");
    }
    else if (row.Type == IF_TYPE_IEEE80211) {
        network.kind = QStringLiteral("wifi");
        HANDLE wlan;
        DWORD version;
        if (WlanOpenHandle(2, nullptr, &version, &wlan) == ERROR_SUCCESS) {
            WLAN_CONNECTION_ATTRIBUTES* connection = nullptr;
            DWORD size = 0;
            if (WlanQueryInterface(wlan, &row.InterfaceGuid, wlan_intf_opcode_current_connection, nullptr,
                                   &size, reinterpret_cast<PVOID*>(&connection), nullptr) == ERROR_SUCCESS) {
                network.signal = int(connection->wlanAssociationAttributes.wlanSignalQuality);
                WlanFreeMemory(connection);
            }
            WlanCloseHandle(wlan, nullptr);
        }
    }
    return network;
}

#else

TunaNetwork TunaNetwork::read(const QString&)
{
    return TunaNetwork();
}

#endif
