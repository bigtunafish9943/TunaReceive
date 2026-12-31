/*
 * The control connection from moonlight-common-c, with the one message TunaReceive adds to it:
 * running one of the commands a TunaStream (or Apollo) PC offers. The sender there is private to
 * its file, so that file is compiled from here rather than changed.
 */
#include "moonlight-common-c/src/ControlStream.c"

#define PTYPE_EXEC_SERVER_COMMAND 0x3000

int TunaRunServerCommand(unsigned char index)
{
    if (peer == NULL || stopping) {
        return -1;
    }
    return sendMessageEnet(PTYPE_EXEC_SERVER_COMMAND, sizeof(index), &index,
                           CTRL_CHANNEL_GENERIC, ENET_PACKET_FLAG_RELIABLE, false) ? 0 : -1;
}
