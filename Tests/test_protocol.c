#include "protocol.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    CodexPacket packet;
    CodexResponse response;
    uint8_t response_result[] = { 1, 1, 1, 1, 0, 3 };
    uint8_t error_status = 0;
    uint8_t text_length = 0;

    assert(protocol_make_request(CODEX_CMD_SET_STATE, 0x01, (uint8_t[]){ 0x03 },
                                 1, &packet));
    assert(packet.bytes[0] == 0x02);
    assert(packet.bytes[1] == 0x01);
    assert(packet.bytes[2] == 0x01);
    assert(packet.bytes[3] == 0x03);
    assert(packet.bytes[63] == 0x01);
    for (size_t i = 4; i < 63; ++i) assert(packet.bytes[i] == 0);

    assert(protocol_build_response(0x01, CODEX_CMD_SET_STATE, CODEX_STATUS_OK,
                                   NULL, 0, &packet));
    assert(packet.bytes[0] == 0x80);
    assert(packet.bytes[1] == 0x01);
    assert(packet.bytes[2] == 0x02);
    assert(packet.bytes[3] == 0x02);
    assert(packet.bytes[4] == 0x00);
    assert(packet.bytes[63] == 0x81);
    assert(protocol_decode_response(packet.bytes, sizeof(packet.bytes), 0x01,
                                    CODEX_CMD_SET_STATE, &response));
    assert(response.status == CODEX_STATUS_OK);
    assert(response.result_length == 0);

    assert(protocol_build_response(0x02, CODEX_CMD_GET_VERSION, CODEX_STATUS_OK,
                                   response_result, sizeof(response_result), &packet));
    assert(protocol_decode_response(packet.bytes, sizeof(packet.bytes), 0x02,
                                    CODEX_CMD_GET_VERSION, &response));
    assert(response.result_length == sizeof(response_result));
    assert(memcmp(response.result, response_result, sizeof(response_result)) == 0);

    {
        uint8_t pixels[24];
        size_t i;
        for (i = 0; i < sizeof(pixels); ++i) pixels[i] = (uint8_t)i;
        assert(protocol_make_request(CODEX_CMD_SET_LED_ALL, 3, pixels,
                                     sizeof(pixels), &packet));
        assert(packet.bytes[2] == 24);
        assert(memcmp(&packet.bytes[3], pixels, sizeof(pixels)) == 0);
        assert(protocol_validate_packet(packet.bytes, sizeof(packet.bytes), &error_status));
    }

    packet.bytes[2] = 61;
    packet.bytes[63] = protocol_xor63(packet.bytes);
    assert(!protocol_validate_packet(packet.bytes, sizeof(packet.bytes), &error_status));
    assert(error_status == CODEX_STATUS_ERR_BAD_LENGTH);
    packet.bytes[2] = 0;
    packet.bytes[63] ^= 0xFF;
    assert(!protocol_validate_packet(packet.bytes, sizeof(packet.bytes), &error_status));
    assert(error_status == CODEX_STATUS_ERR_BAD_XOR);

    assert(protocol_make_set_text(4, 0, "abc\xFFlong", &packet, &text_length));
    assert(text_length == 8);
    assert(packet.bytes[0] == CODEX_CMD_SET_TEXT);
    assert(packet.bytes[3] == 0);
    assert(packet.bytes[4] == 'a');
    assert(packet.bytes[7] == '?');

    puts("test_protocol: PASS");
    return 0;
}
