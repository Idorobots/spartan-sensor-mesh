#ifndef SSM_TEST_MDNS_H
#define SSM_TEST_MDNS_H

#include <tuple>
#include <vector>
#include "Arduino.h"

struct TestAddress {
  String address;
  String toString() const { return address; }
};

struct TestMDNS {
  struct Result {
    String hostname;
    String ip;
    uint16_t port;
  };
  bool beginResult = true;
  String advertisedName;
  String queriedService;
  String queriedProtocol;
  unsigned int updates = 0;
  std::vector<Result> results;
  std::vector<std::tuple<String, String, uint16_t>> services;

  bool begin(const char *name) { advertisedName = name; return beginResult; }
  void addService(const char *name, const char *protocol, uint16_t port) {
    services.emplace_back(name, protocol, port);
  }
  int queryService(const char *service, const char *protocol) {
    queriedService = service;
    queriedProtocol = protocol;
    return results.size();
  }
  String hostname(unsigned int index) const {
    return index < results.size() ? results[index].hostname : String("");
  }
  TestAddress IP(unsigned int index) const { return {results.at(index).ip}; }
  uint16_t port(unsigned int index) const { return results.at(index).port; }
  void update() { updates++; }
};

extern TestMDNS MDNS;

#endif
