#include "motextractor.hpp"
#include "spidecoder.hpp"

#include <algorithm>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sstream>
#include <utility>

extern "C" {
#include "lib_crc.h"
}

namespace {
const uint16_t kMotPacketAddress = 1;
const uint16_t kFecPacketAddress = 1022;
const size_t kMaxMotObjectSize = 64 * 1024 * 1024;

uint16_t packet_crc(const uint8_t *data, size_t size)
{
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; ++i) {
        crc = update_crc_ccitt(crc, data[i]);
    }
    return static_cast<uint16_t>(~crc);
}

std::string safe_filename(const std::string& name)
{
    std::string result = name;
    for (char& c : result) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
                c == '"' || c == '<' || c == '>' || c == '|') {
            c = '_';
        }
    }
    if (result.empty() || result == "." || result == "..") {
        return "object";
    }
    return result;
}

bool read_parameter_length(const uint8_t *data, size_t size, size_t& offset,
        size_t& field_size)
{
    if (offset >= size) return false;
    const uint8_t pli_id = data[offset++];
    const unsigned pli = pli_id >> 6;
    switch (pli) {
        case 0: field_size = 0; break;
        case 1: field_size = 1; break;
        case 2: field_size = 4; break;
        case 3:
            if (offset >= size) return false;
            field_size = data[offset] & 0x7f;
            if (data[offset++] & 0x80) {
                if (offset >= size) return false;
                field_size = (field_size << 8) | data[offset++];
            }
            break;
        default: return false;
    }
    return field_size <= size - offset;
}
}

void MotExtractor::SegmentedEntity::reset()
{
    segments.clear();
    last_segment = -1;
}

bool MotExtractor::SegmentedEntity::add(uint16_t number, bool last,
        const uint8_t *data, size_t size)
{
    if (size > kMaxMotObjectSize || number > 32767) {
        reset();
        return false;
    }
    segments[number] = std::vector<uint8_t>(data, data + size);
    if (last) last_segment = number;
    return complete();
}

bool MotExtractor::SegmentedEntity::complete() const
{
    if (last_segment < 0 || segments.size() != static_cast<size_t>(last_segment + 1)) {
        return false;
    }
    for (int i = 0; i <= last_segment; ++i) {
        if (segments.count(static_cast<uint16_t>(i)) == 0) return false;
    }
    return true;
}

std::vector<uint8_t> MotExtractor::SegmentedEntity::join() const
{
    std::vector<uint8_t> result;
    for (int i = 0; i <= last_segment; ++i) {
        const auto& segment = segments.at(static_cast<uint16_t>(i));
        result.insert(result.end(), segment.begin(), segment.end());
    }
    return result;
}

MotExtractor::MotExtractor(int subchannel_id)
{
    std::ostringstream path;
    path << "stream-" << subchannel_id << "-mot";
    output_directory = path.str();
    if (mkdir(output_directory.c_str(), 0775) != 0 && errno != EEXIST) {
        perror("Could not create MOT output directory");
        output_directory.clear();
    }
}

void MotExtractor::push(const uint8_t *data, size_t size)
{
    packet_buffer.insert(packet_buffer.end(), data, data + size);
    while (packet_buffer.size() >= 24) {
        const size_t packet_size = ((packet_buffer[0] >> 6) + 1) * 24;
        if (packet_buffer.size() < packet_size) return;

        const uint8_t *packet = packet_buffer.data();
        const unsigned address = ((packet[0] & 0x03) << 8) | packet[1];
        if (address != kFecPacketAddress) {
            consume_packet(packet, packet_size);
        }
        packet_buffer.erase(packet_buffer.begin(), packet_buffer.begin() + packet_size);
    }
}

bool MotExtractor::consume_packet(const uint8_t *packet, size_t packet_size)
{
    const unsigned continuity = (packet[0] >> 4) & 0x03;
    const unsigned first_last = (packet[0] >> 2) & 0x03;
    const unsigned address = ((packet[0] & 0x03) << 8) | packet[1];
    const bool command = (packet[2] & 0x80) != 0;
    const size_t useful_size = packet[2] & 0x7f;

    if (address != kMotPacketAddress || command) return true;
    if (packet_size < 5 || useful_size > packet_size - 5 ||
            packet_crc(packet, packet_size - 2) !=
            static_cast<uint16_t>((packet[packet_size - 2] << 8) | packet[packet_size - 1])) {
        assembling_data_group = false;
        data_group.clear();
        last_continuity_index = -1;
        return false;
    }

    if (last_continuity_index >= 0 && continuity != ((last_continuity_index + 1) & 3)) {
        assembling_data_group = false;
        data_group.clear();
    }
    last_continuity_index = continuity;

    if (first_last == 2 || first_last == 3) {
        data_group.clear();
        assembling_data_group = true;
    }
    else if (!assembling_data_group) {
        return false;
    }

    data_group.insert(data_group.end(), packet + 3, packet + 3 + useful_size);
    if (first_last == 1 || first_last == 3) {
        assembling_data_group = false;
        consume_data_group(data_group);
        data_group.clear();
    }
    return true;
}

void MotExtractor::consume_data_group(const std::vector<uint8_t>& group)
{
    if (group.size() < 2) return;
    const uint8_t flags = group[0];
    const bool extension = (flags & 0x80) != 0;
    const bool has_crc = (flags & 0x40) != 0;
    const bool segmented = (flags & 0x20) != 0;
    const bool user_access = (flags & 0x10) != 0;
    const unsigned type = flags & 0x0f;
    if (has_crc && (group.size() < 4 ||
            packet_crc(group.data(), group.size() - 2) !=
            static_cast<uint16_t>((group[group.size() - 2] << 8) | group.back()))) {
        return;
    }

    size_t offset = 2;
    if (extension) offset += 2;
    uint16_t segment_number = 0;
    bool last_segment = true;
    if (segmented) {
        if (offset + 2 > group.size()) return;
        last_segment = (group[offset] & 0x80) != 0;
        segment_number = ((group[offset] & 0x7f) << 8) | group[offset + 1];
        offset += 2;
    }

    uint16_t transport_id = 0;
    if (user_access) {
        if (offset >= group.size()) return;
        const uint8_t access = group[offset++];
        const size_t address_length = access & 0x0f;
        const bool has_transport_id = (access & 0x10) != 0;
        if (has_transport_id) {
            if (offset + 2 > group.size() || address_length < 2) return;
            transport_id = (group[offset] << 8) | group[offset + 1];
            offset += 2;
        }
        const size_t remaining_address = address_length - (has_transport_id ? 2 : 0);
        if (offset + remaining_address > group.size()) return;
        offset += remaining_address;
    }

    if (type != 4 && type != 6) return;
    if (offset + 2 > group.size()) return;
    const size_t segment_size = ((group[offset] & 0x1f) << 8) | group[offset + 1];
    offset += 2;
    const size_t data_size = group.size() - offset - (has_crc ? 2 : 0);
    if (segment_size > data_size) return;

    if (type == 6) {
        if (directory_transport_id != transport_id) {
            directory.reset();
            directory_transport_id = transport_id;
        }
        if (directory.add(segment_number, last_segment, group.data() + offset, segment_size)) {
            parse_directory(transport_id, directory.join());
        }
    }
    else {
        auto object = objects.find(transport_id);
        if (object == objects.end()) return;
        if (object->second.body.add(segment_number, last_segment,
                    group.data() + offset, segment_size)) {
            const std::vector<uint8_t> body = object->second.body.join();
            if (body.size() == object->second.body_size) {
                write_object(transport_id, object->second);
                object->second.body.reset();
            }
        }
    }
}

void MotExtractor::parse_directory(uint16_t transport_id,
        const std::vector<uint8_t>& data)
{
    if (data.size() < 13) return;
    const size_t directory_size = ((data[0] & 0x3f) << 24) |
            (data[1] << 16) | (data[2] << 8) | data[3];
    const size_t number_of_objects = (data[4] << 8) | data[5];
    const size_t extension_size = (data[11] << 8) | data[12];
    if (directory_size > data.size() || directory_size < 13 + extension_size ||
            number_of_objects > 4096) return;

    size_t offset = 13;
    const size_t extension_end = offset + extension_size;
    while (offset < extension_end) {
        size_t field_size = 0;
        if (!read_parameter_length(data.data(), extension_end, offset, field_size)) return;
        offset += field_size;
    }

    std::map<uint16_t, MotObjectInfo> parsed_objects;
    for (size_t count = 0; count < number_of_objects; ++count) {
        if (offset + 9 > directory_size) return;
        const uint16_t object_id = (data[offset] << 8) | data[offset + 1];
        const uint8_t *header = data.data() + offset + 2;
        const size_t header_size = ((header[3] & 0x0f) << 9) |
                (header[4] << 1) | ((header[5] >> 7) & 1);
        if (header_size < 7 || header_size > directory_size - offset - 2) return;
        MotObjectInfo object;
        if (!parse_object_header(object, header, header_size)) return;
        parsed_objects[object_id] = object;
        offset += 2 + header_size;
    }
    if (parsed_objects.size() == number_of_objects) {
        objects.swap(parsed_objects);
        directory_transport_id = transport_id;
    }
}

bool MotExtractor::parse_object_header(MotObjectInfo& object,
    const uint8_t *data, size_t size)
{
    if (size < 7) return false;
    const size_t header_size = ((data[3] & 0x0f) << 9) |
            (data[4] << 1) | ((data[5] >> 7) & 1);
    if (header_size != size) return false;

    object.body_size = (static_cast<uint32_t>(data[0]) << 20) |
            (static_cast<uint32_t>(data[1]) << 12) |
            (static_cast<uint32_t>(data[2]) << 4) | (data[3] >> 4);
    if (object.body_size > kMaxMotObjectSize) return false;
    object.content_type = (data[5] >> 1) & 0x3f;
    object.content_subtype = ((data[5] & 1) << 8) | data[6];

    size_t offset = 7;
    while (offset < header_size) {
        const uint8_t parameter = data[offset];
        const unsigned pli = parameter >> 6;
        const unsigned id = parameter & 0x3f;
        size_t field_size = 0;
        if (!read_parameter_length(data, header_size, offset, field_size)) return false;
        if (id == 0x0c && field_size >= 1) {
            const uint8_t charset = data[offset] >> 4;
            object.content_name.assign(reinterpret_cast<const char *>(data + offset + 1), field_size - 1);
            if (charset != 0 && charset != 4 && charset != 15) {
                object.content_name.clear();
            }
        }
        offset += field_size;
        (void)pli;
    }

    return true;
}

void MotExtractor::write_object(uint16_t transport_id, const MotObjectInfo& object)
{
    if (output_directory.empty()) return;
    const std::string name = safe_filename(object.content_name.empty() ?
            (std::string("object-") + std::to_string(transport_id)) : object.content_name);
    const std::vector<uint8_t> body = object.body.join();
    std::ostringstream path;
    path << output_directory << "/" << name;
    if (object.content_type == 7 && object.content_subtype <= 2) {
        path << ".spi";
    }
    FILE *file = fopen(path.str().c_str(), "wb");
    if (!file) {
        perror("Could not open MOT object output");
        return;
    }
    if (!body.empty() && fwrite(body.data(), body.size(), 1, file) != 1) {
        perror("Could not write MOT object output");
    }
    fclose(file);

    if (object.content_type == 7 && object.content_subtype <= 2) {
        std::string xml;
        if (decode_spi_binary(body, xml)) {
            std::ostringstream xml_path;
            xml_path << output_directory << "/" << name;
            FILE *xml_file = fopen(xml_path.str().c_str(), "wb");
            if (!xml_file) {
                perror("Could not open decoded SPI XML output");
                return;
            }
            if (!xml.empty() && fwrite(xml.data(), xml.size(), 1, xml_file) != 1) {
                perror("Could not write decoded SPI XML output");
            }
            fclose(xml_file);
        }
        else {
            fprintf(stderr, "Could not decode SPI object %u (%s)\n",
                    transport_id, name.c_str());
        }
    }
}
