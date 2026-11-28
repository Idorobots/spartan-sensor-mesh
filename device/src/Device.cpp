#include <limits>
#include "Device.hpp"

namespace {

String sanitizeMetricName(const String &value) {
  String result;
  bool separator = false;
  for (unsigned int i = 0; i < value.length(); i++) {
    char c = value[i];
    if (c >= 'A' && c <= 'Z') {
      c += 'a' - 'A';
    }
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
      result += c;
      separator = false;
    } else if (!separator) {
      result += '_';
      separator = true;
    }
  }
  // Match the agent's stripPrefix/stripSuffix, including literal underscores.
  if (result.startsWith("_")) {
    result.remove(0, 1);
  }
  if (result.endsWith("_")) {
    result.remove(result.length() - 1);
  }
  return result;
}

String metricName(const Reading<float> &reading, uint8_t kind) {
  String base = String("ssm_") + sanitizeMetricName(reading.model()) + "_" + sanitizeMetricName(reading.type());
  if (kind == 1) {
    return base + "_errors_total";
  }
  if (kind == 2) {
    return base + "_measurements_total";
  }
  String unit = sanitizeMetricName(reading.value()->unit());
  return unit.length() == 0 ? base : base + "_" + unit;
}

void writeEscaped(Print &output, const String &value, bool label) {
  for (unsigned int i = 0; i < value.length(); i++) {
    char c = value[i];
    if (c == '\\' || (label && c == '"')) {
      output.write('\\');
    }
    if (c == '\n') {
      output.print("\\n");
    } else {
      output.write(c);
    }
  }
}

void writeLabel(Print &output, const char *key, const String &value) {
  output.print(key);
  output.print("=\"");
  writeEscaped(output, value, true);
  output.write('"');
}

void writeSample(Print &output, const Device &device, const Reading<float> &reading, const String &name, uint8_t kind) {
  output.print(name);
  output.write('{');
  writeLabel(output, "group", device.group());
  output.write(',');
  writeLabel(output, "model", device.model());
  output.write(',');
  writeLabel(output, "name", device.name());
  output.write(',');
  writeLabel(output, "reading_name", reading.name());
  output.write(',');
  writeLabel(output, "status", reading.status());
  output.print("} ");
  if (kind == 0) {
    float value = reading.value()->last();
    if (isnan(value)) {
      output.print("NaN");
    } else if (isinf(value)) {
      output.print(value < 0 ? "-Inf" : "+Inf");
    } else {
      // Round-trip float precision without Arduino Print's default two decimals.
      char number[32];
      snprintf(number, sizeof(number), "%.*g", std::numeric_limits<float>::max_digits10, (double)value);
      output.print(number);
    }
  } else {
    output.print((unsigned long)(kind == 1 ? reading.errors() : reading.measurements()));
  }
  output.write('\n');
}

}

Device::Device(): Device("", "", "", "")
{}

Device::Device(String m, String p): Device(m, "", "", p)
{}

Device::Device(String m, String n, String p): Device(m, n, n, p) {
}

Device::Device(String m, String g, String n, String p): dModel(m), dName(n), dPass(p), dGroup(g), list(nullptr) {
#ifdef ESP32
  uint32_t chipId = (uint32_t)(ESP.getEfuseMac() >> 32);
#endif

#ifdef ESP8266
  uint32_t chipId = (uint32_t)ESP.getChipId();
#endif

  dName = (dName == "") ? String("SSM-") + String(chipId, HEX) : dName;
  dGroup = (dGroup == "") ? dName : dGroup;
}

Device::~Device() {
  if (this->list != nullptr) {
    delete this->list;
  }
}

void Device::attach(const Reading<float> *s) {
  list = new List<const Reading<float>*>(s, list);
}

void Device::attach(const Sensor *s) {
  s->connect(this);
}

String Device::model() const {
  return this->dModel;
}

String Device::name() const {
  return this->dName;
}

String Device::password() const {
  return this->dPass;
}

String Device::group() const {
  return this->dGroup;
}

JSONVar Device::toJSONVar() const {
  JSONVar json;

  json["model"] = this->model();
  json["name"] = this->name();
  json["group"] = this->group();

  JSONVar readings;
  json["readings"] = readings;

  uint16_t i = 0;

  foreach<const Reading<float>*>(list, [&json, &i](const Reading<float> *r) {
    JSONVar reading = r->toJSONVar();
    json["readings"][i] = reading;
    i++;
  });

  return json;
}

String Device::toJSON() const {
  return JSON.stringify(this->toJSONVar());
}

void Device::writeMetrics(Print &output) const {
  // Scan the small reading list rather than retaining a full response or a set
  // of metric families in RAM. All samples of a family must remain together.
  for (auto first = this->list; first != nullptr; first = first->next) {
    for (uint8_t kind = 0; kind < 3; kind++) {
      String name = metricName(*first->item, kind);
      bool seen = false;
      for (auto prior = this->list; prior != first && !seen; prior = prior->next) {
        for (uint8_t other = 0; other < 3; other++) {
          if (metricName(*prior->item, other) == name) {
            seen = true;
          }
        }
      }
      for (uint8_t other = 0; other < kind; other++) {
        if (metricName(*first->item, other) == name) {
          seen = true;
        }
      }
      if (seen) {
        continue;
      }

      output.print("# HELP ");
      output.print(name);
      output.print(kind == 0 ? " Current value of the \"" :
        kind == 1 ? " Total number of errors for the \"" : " Total number of measurements for the \"");
      writeEscaped(output, first->item->name(), false);
      output.print("\" reading.\n# TYPE ");
      output.print(name);
      output.print(kind == 0 ? " gauge\n" : " counter\n");

      for (auto sample = first; sample != nullptr; sample = sample->next) {
        for (uint8_t other = 0; other < 3; other++) {
          if (metricName(*sample->item, other) == name) {
            writeSample(output, *this, *sample->item, name, other);
          }
        }
      }
    }
  }
}
