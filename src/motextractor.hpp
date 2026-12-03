/*
    MOT packet and object extraction for packet-mode MSC subchannels.
*/

#pragma once

#include <stdint.h>
#include <map>
#include <string>
#include <vector>

class MotExtractor {
    public:
        explicit MotExtractor(int subchannel_id);
        void push(const uint8_t *data, size_t size);

    private:
        struct SegmentedEntity {
            std::map<uint16_t, std::vector<uint8_t> > segments;
            int last_segment = -1;

            void reset();
            bool add(uint16_t number, bool last, const uint8_t *data, size_t size);
            bool complete() const;
            std::vector<uint8_t> join() const;
        };

        struct MotObjectInfo {
            uint32_t body_size = 0;
            uint16_t content_type = 0;
            uint16_t content_subtype = 0;
            std::string content_name;
            SegmentedEntity body;
        };

        bool consume_packet(const uint8_t *packet, size_t packet_size);
        void consume_data_group(const std::vector<uint8_t>& group);
        void parse_directory(uint16_t transport_id, const std::vector<uint8_t>& data);
        bool parse_object_header(MotObjectInfo& object, const uint8_t *data,
            size_t size);
        void write_object(uint16_t transport_id, const MotObjectInfo& object);
        std::string output_directory;
        std::vector<uint8_t> packet_buffer;
        std::vector<uint8_t> data_group;
        bool assembling_data_group = false;
        int last_continuity_index = -1;
        SegmentedEntity directory;
        uint16_t directory_transport_id = 0;
        std::map<uint16_t, MotObjectInfo> objects;
};
