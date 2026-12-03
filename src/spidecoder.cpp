#include "spidecoder.hpp"

#include <map>
#include <sstream>
#include <utility>
#include <iomanip>

namespace {
struct Element {
    uint8_t tag = 0;
    std::map<std::string, std::string> attributes;
    std::vector<Element> children;
    std::string text;
};

const char *element_name(uint8_t tag)
{
    switch (tag) {
        case 0x02: return "epg";
        case 0x03: return "serviceInformation";
        case 0x10: return "shortName";
        case 0x11: return "mediumName";
        case 0x12: return "longName";
        case 0x13: return "mediaDescription";
        case 0x14: return "genre";
        case 0x16: return "keywords";
        case 0x17: return "memberOf";
        case 0x18: return "link";
        case 0x19: return "location";
        case 0x1a: return "shortDescription";
        case 0x1b: return "longDescription";
        case 0x1c: return "programme";
        case 0x20: return "programmeGroups";
        case 0x21: return "schedule";
        case 0x23: return "programmeGroup";
        case 0x24: return "scope";
        case 0x25: return "serviceScope";
        case 0x26: return "ensemble";
        case 0x28: return "service";
        case 0x29: return "bearer";
        case 0x2b: return "multimedia";
        case 0x2c: return "time";
        case 0x2d: return "bearer";
        case 0x2e: return "programmeEvent";
        case 0x2f: return "relativeTime";
        case 0x31: return "radiodns";
        case 0x32: return "geolocation";
        case 0x33: return "country";
        case 0x34: return "point";
        case 0x35: return "polygon";
        case 0x36: return "onDemand";
        case 0x37: return "presentationTime";
        case 0x38: return "acquisitionTime";
        default: return nullptr;
    }
}

bool parse_length(const std::vector<uint8_t>& data, size_t& offset,
        size_t limit, size_t& length)
{
    if (offset >= limit) return false;
    uint8_t marker = data[offset++];
    if (marker < 0xfe) {
        length = marker;
    }
    else if (marker == 0xfe) {
        if (limit - offset < 2) return false;
        length = (data[offset] << 8) | data[offset + 1];
        offset += 2;
    }
    else {
        if (limit - offset < 3) return false;
        length = (static_cast<size_t>(data[offset]) << 16) |
                (static_cast<size_t>(data[offset + 1]) << 8) | data[offset + 2];
        offset += 3;
    }
    return length <= limit - offset;
}

std::string hex_value(const std::string& value);
bool is_string_attribute(uint8_t parent, unsigned id);
std::string bearer_uri(const std::string& value);
std::string iso_timepoint(const std::string& value);

bool parse_element(const std::vector<uint8_t>& data, size_t& offset,
        size_t limit, Element& element, std::map<uint8_t, std::string>& tokens,
        unsigned depth)
{
    if (depth > 64 || offset >= limit) return false;
    const uint8_t tag = data[offset++];
    size_t length = 0;
    if (!parse_length(data, offset, limit, length)) return false;
    const size_t end = offset + length;

    if (tag == 0x04) {
        while (offset < end) {
            if (end - offset < 2) return false;
            const uint8_t token = data[offset++];
            const size_t token_length = data[offset++];
            if (token_length > end - offset) return false;
            tokens[token] = std::string(data.begin() + offset,
                    data.begin() + offset + token_length);
            offset += token_length;
        }
        return true;
    }
    if (tag == 0x05) {
        offset = end;
        return true;
    }
    if (tag == 0x06) {
        if (element.tag == 0x02 || element.tag == 0x03) {
            element.attributes["xml:lang"] = std::string(data.begin() + offset,
                    data.begin() + end);
        }
        offset = end;
        return true;
    }
    if (tag == 0x01) {
        if (element.tag == 0) return false;
        element.text.append(data.begin() + offset, data.begin() + end);
        offset = end;
        return true;
    }

    if (tag >= 0x80) {
        if (element.tag == 0) return false;
        const unsigned id = tag;
        std::string name;
        if (element.tag == 0x03) {
            if (id == 0x80) name = "version";
            else if (id == 0x81) name = "creationTime";
            else if (id == 0x82) name = "originator";
            else if (id == 0x83) name = "serviceProvider";
        }
        else if (element.tag == 0x26 && id == 0x80 && length == 3) {
            std::ostringstream value;
            value << std::hex << std::setfill('0') << std::setw(2) << unsigned(data[offset])
                  << std::setw(2) << unsigned(data[offset + 1])
                  << std::setw(2) << unsigned(data[offset + 2]);
            element.attributes["id"] = value.str();
            offset = end;
            return true;
        }
        else if ((element.tag >= 0x10 && element.tag <= 0x12) ||
                element.tag == 0x1a || element.tag == 0x1b ||
                element.tag == 0x16) {
            if (id == 0x80) name = "xml:lang";
        }
        else if (element.tag == 0x2b) {
            if (id == 0x80) name = "mimeValue";
            else if (id == 0x81) name = "xml:lang";
            else if (id == 0x82) name = "url";
            else if (id == 0x83) name = "type";
            else if (id == 0x84) name = "width";
            else if (id == 0x85) name = "height";
        }
        else if (element.tag == 0x21 || element.tag == 0x20) {
            if (id == 0x80) name = "version";
            else if (id == 0x81) name = "creationTime";
            else if (id == 0x82) name = "originator";
        }
        else if (element.tag == 0x23) {
            if (id == 0x80) name = "id";
            else if (id == 0x81) name = "shortId";
            else if (id == 0x82) name = "version";
            else if (id == 0x83) name = "type";
            else if (id == 0x84) name = "numOfItems";
        }
        else if (element.tag == 0x24) {
            if (id == 0x80) name = "startTime";
            else if (id == 0x81) name = "stopTime";
        }
        else if (element.tag == 0x25) {
            if (id == 0x80) name = "id";
        }
        else if (element.tag == 0x29 || element.tag == 0x2d) {
            if (id == 0x80) name = "id";
            else if (id == 0x82) name = "url";
        }
        else if (element.tag == 0x2c || element.tag == 0x2f) {
            if (id == 0x80) name = "time";
            else if (id == 0x81) name = "duration";
            else if (id == 0x82) name = "actualTime";
            else if (id == 0x83) name = "actualDuration";
        }
        else if (element.tag == 0x18) {
            if (id == 0x80) name = "uri";
            else if (id == 0x81) name = "mimeValue";
            else if (id == 0x82) name = "xml:lang";
            else if (id == 0x83) name = "description";
            else if (id == 0x84) name = "expiryTime";
        }
        else if (element.tag == 0x1c || element.tag == 0x2e) {
            if (id == 0x80) name = "id";
            else if (id == 0x81) name = "shortId";
            else if (id == 0x82) name = "version";
            else if (id == 0x83) name = "recommendation";
            else if (id == 0x84) name = "broadcast";
            else if (id == 0x86) name = "xml:lang";
        }
        else if (element.tag == 0x17) {
            if (id == 0x80) name = "id";
            else if (id == 0x81) name = "shortId";
            else if (id == 0x82) name = "index";
        }
        else if (element.tag == 0x14) {
            if (id == 0x80) name = "href";
            else if (id == 0x81) name = "type";
        }
        else if (element.tag == 0x31) {
            if (id == 0x80) name = "fqdn";
            else if (id == 0x81) name = "serviceIdentifier";
        }
        else if (element.tag == 0x32) {
            if (id == 0x80) name = "xml:id";
            else if (id == 0x81) name = "ref";
        }
        else if (element.tag == 0x37) {
            if (id == 0x80) name = "start";
            else if (id == 0x81) name = "end";
            else if (id == 0x82) name = "duration";
        }
        else if (element.tag == 0x38) {
            if (id == 0x80) name = "start";
            else if (id == 0x81) name = "end";
        }
        if (name.empty()) {
            std::ostringstream unknown;
            unknown << "attr" << std::hex << id;
            name = unknown.str();
        }
        std::string value(data.begin() + offset, data.begin() + end);
        if (name == "version" || name == "width" || name == "height" ||
                name == "numOfItems" || name == "shortId" || name == "index" ||
                name == "duration") {
            unsigned number = 0;
            for (uint8_t byte : value) number = (number << 8) | byte;
            std::ostringstream numeric;
            numeric << number;
            value = numeric.str();
        }
        else if (name == "type" && element.tag == 0x2b && value.size() == 1) {
            switch (static_cast<uint8_t>(value[0])) {
                case 2: value = "logo_unrestricted"; break;
                case 4: value = "logo_colour_square"; break;
                case 6: value = "logo_colour_rectangle"; break;
            }
        }
        else if (name == "href" && element.tag == 0x14 && !value.empty()) {
            static const char *schemas[] = {
                "", "IntentionCS", "FormatCS", "ContentCS", "IntendedAudienceCS",
                "OriginationCS", "ContentAlertCS", "MediaTypeCS", "AtmosphereCS"
            };
            const unsigned scheme = static_cast<uint8_t>(value[0]) & 0x0f;
            if (scheme >= 1 && scheme <= 8) {
                std::ostringstream href;
                href << "urn:tva:metadata:" << schemas[scheme] << ":2010:" << scheme;
                for (size_t i = 1; i < value.size() && i < 4; ++i) {
                    href << "." << static_cast<unsigned>(static_cast<uint8_t>(value[i]));
                }
                value = href.str();
            }
            else {
                value = hex_value(value);
            }
        }
        else if (name == "type" && value.size() == 1 && element.tag == 0x14) {
            switch (static_cast<uint8_t>(value[0])) {
                case 1: value = "main"; break;
                case 2: value = "secondary"; break;
                case 3: value = "other"; break;
            }
        }
        else if (name == "recommendation" && value.size() == 1) {
            value = static_cast<uint8_t>(value[0]) == 2 ? "yes" : "no";
        }
        else if (name == "broadcast" && value.size() == 1) {
            value = static_cast<uint8_t>(value[0]) == 2 ? "off-air" : "on-air";
        }
        else if (name == "type" && value.size() == 1 && element.tag == 0x23) {
            static const char *types[] = {"", "", "series", "show", "programConcept",
                "magazine", "programCompilation", "otherCollection", "otherChoice", "topic"};
            const unsigned type = static_cast<uint8_t>(value[0]);
            value = type < sizeof(types) / sizeof(types[0]) ? types[type] : "";
        }
        else if ((element.tag == 0x25 || element.tag == 0x29 || element.tag == 0x2d) && id == 0x80) {
            value = bearer_uri(value);
        }
        else if (name == "creationTime" || name == "startTime" || name == "stopTime" ||
                name == "time" || name == "actualTime" || name == "expiryTime" ||
                (element.tag == 0x37 && (id == 0x80 || id == 0x81)) ||
                (element.tag == 0x38 && (id == 0x80 || id == 0x81))) {
            value = iso_timepoint(value);
        }
        else if (!is_string_attribute(element.tag, id)) {
            value = hex_value(value);
        }
        element.attributes[name] = value;
        offset = end;
        return true;
    }

    if (!element_name(tag)) return false;
    Element child;
    child.tag = tag;
    while (offset < end) {
        const size_t old_offset = offset;
        if (!parse_element(data, offset, end, child, tokens, depth + 1) || offset <= old_offset) {
            return false;
        }
    }
    if (element.tag == 0) element = std::move(child);
    else element.children.push_back(std::move(child));
    return true;
}

std::string escape_xml(const std::string& value, bool attribute)
{
    std::string out;
    for (char c : value) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': if (attribute) out += "&quot;"; else out += c; break;
            case '\'': if (attribute) out += "&apos;"; else out += c; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string hex_value(const std::string& value)
{
    std::ostringstream out;
    out << "0x" << std::hex << std::setfill('0');
    for (unsigned char byte : value) out << std::setw(2) << unsigned(byte);
    return out.str();
}

std::string bearer_uri(const std::string& value)
{
    if (value.size() < 3) return hex_value(value);
    size_t offset = 1;
    const uint8_t flags = static_cast<uint8_t>(value[0]);
    const unsigned scids = flags & 0x0f;
    const bool long_sid = (flags & 0x10) != 0;
    unsigned ecc = 0;
    unsigned eid = 0;
    if (flags & 0x40) {
        if (value.size() < 6) return hex_value(value);
        ecc = static_cast<uint8_t>(value[offset++]);
        eid = static_cast<uint8_t>(value[offset++]);
        eid = (eid << 8) | static_cast<uint8_t>(value[offset++]);
    }
    const size_t sid_size = long_sid ? 4 : 2;
    if (value.size() - offset < sid_size) return hex_value(value);
    uint32_t sid = 0;
    for (size_t i = 0; i < sid_size; ++i) {
        sid = (sid << 8) | static_cast<uint8_t>(value[offset++]);
    }
    const unsigned gcc = long_sid ? ((sid >> 28) & 0x0f) : ((sid >> 12) & 0x0f);
    std::ostringstream uri;
    uri << "dab:" << std::hex << gcc << std::setfill('0') << std::setw(2) << ecc
        << "." << std::setw(4) << eid << "." << std::setw(long_sid ? 8 : 4)
        << sid << "." << scids;
    return uri.str();
}

std::string iso_timepoint(const std::string& value)
{
    if (value.size() < 4) return hex_value(value);
    const uint32_t packed = (static_cast<uint32_t>(static_cast<uint8_t>(value[0])) << 24) |
            (static_cast<uint32_t>(static_cast<uint8_t>(value[1])) << 16) |
            (static_cast<uint32_t>(static_cast<uint8_t>(value[2])) << 8) |
            static_cast<uint8_t>(value[3]);
    const int mjd = (packed >> 14) & 0x1ffff;
    const int hour = (packed >> 6) & 0x1f;
    const int minute = packed & 0x3f;
    unsigned seconds = 0;
    unsigned milliseconds = 0;
    size_t offset = 4;
    if (packed & (1u << 11)) {
        if (value.size() < offset + 2) return hex_value(value);
        const uint16_t sec_msec = static_cast<uint8_t>(value[offset]) << 8;
        seconds = sec_msec >> 10;
        milliseconds = sec_msec & 0x3ff;
        offset += 2;
    }
    int lto_half_hours = 0;
    if (packed & (1u << 12)) {
        if (value.size() <= offset) return hex_value(value);
        const uint8_t lto = static_cast<uint8_t>(value[offset]);
        lto_half_hours = lto & 0x1f;
        if (lto & 0x20) lto_half_hours = -lto_half_hours;
    }

    const int64_t days = static_cast<int64_t>(mjd) - 40587;
    const int64_t z = days + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int year = static_cast<int>(yoe) + static_cast<int>(era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned day = doy - (153 * mp + 2) / 5 + 1;
    const unsigned month = mp + (mp < 10 ? 3 : -9);
    year += month <= 2;

    const int offset_minutes = lto_half_hours * 30;
    const char sign = offset_minutes < 0 ? '-' : '+';
    const int absolute_offset = offset_minutes < 0 ? -offset_minutes : offset_minutes;
    char result[64];
    snprintf(result, sizeof(result), "%04d-%02u-%02uT%02d:%02d:%02u.%03u%c%02d:%02d",
            year, month, day, hour, minute, seconds, milliseconds, sign,
            absolute_offset / 60, absolute_offset % 60);
    return result;
}

bool is_string_attribute(uint8_t parent, unsigned id)
{
    if (parent == 0x03) return id == 0x82 || id == 0x83;
    if ((parent >= 0x10 && parent <= 0x12) || parent == 0x16 ||
            parent == 0x1a || parent == 0x1b) return id == 0x80;
    if (parent == 0x2b) return id == 0x80 || id == 0x81 || id == 0x82;
    if (parent == 0x20 || parent == 0x21) return id == 0x82;
    if (parent == 0x1c || parent == 0x2e || parent == 0x23 || parent == 0x17)
        return id == 0x80;
    if (parent == 0x18) return id <= 0x83;
    if (parent == 0x31 || parent == 0x32) return true;
    if (parent == 0x2d) return id == 0x82;
    return false;
}

std::string token_replace(std::string value,
        const std::map<uint8_t, std::string>& tokens)
{
    std::string out;
    for (unsigned char c : value) {
        auto token = tokens.find(c);
        if (token == tokens.end()) out += static_cast<char>(c);
        else out += token->second;
    }
    return out;
}

void render(const Element& element, const std::map<uint8_t, std::string>& tokens,
        std::string& xml)
{
    const char *name = element_name(element.tag);
    if (!name) return;
    xml += "<";
    xml += name;
    for (const auto& attribute : element.attributes) {
        xml += " ";
        xml += attribute.first;
        xml += "=\"";
        xml += escape_xml(token_replace(attribute.second, tokens), true);
        xml += "\"";
    }
    if (element.children.empty() && element.text.empty()) {
        xml += "/>";
        return;
    }
    xml += ">";
    if (!element.text.empty()) xml += escape_xml(token_replace(element.text, tokens), false);
    for (const Element& child : element.children) render(child, tokens, xml);
    xml += "</";
    xml += name;
    xml += ">";
}
}

bool decode_spi_binary(const std::vector<uint8_t>& data, std::string& xml)
{
    std::map<uint8_t, std::string> tokens;
    Element root;
    size_t offset = 0;
    while (offset < data.size()) {
        const size_t old_offset = offset;
        if (!parse_element(data, offset, data.size(), root, tokens, 0) || offset <= old_offset) {
            return false;
        }
    }
    if (root.tag != 0x02 && root.tag != 0x03) return false;
    xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";
    root.attributes["xmlns"] = "http://www.worlddab.org/schemas/spi/31";
    render(root, tokens, xml);
    xml += "\n";
    return true;
}
