#include "host/Test.hpp"
#include "Mesh.hpp"

std::vector<Host> hosts(Mesh &mesh) {
  std::vector<Host> result;
  foreach<Host>(mesh.getHosts(), [&](Host host) { result.push_back(host); });
  return result;
}

void testBeginAdvertisesAndAddsSelf() {
  MDNS = TestMDNS();
  Mesh mesh;
  CHECK(mesh.getHosts() == nullptr);
  CHECK(mesh.begin("office", "192.0.2.1", 8080));
  CHECK((hosts(mesh) == std::vector<Host>{Host("office", "192.0.2.1", 8080)}));
  CHECK(MDNS.advertisedName == "office");
  CHECK(MDNS.services.size() == 2);
  CHECK((MDNS.services[0] == std::make_tuple(String("http"), String("tcp"), (uint16_t)8080)));
  CHECK((MDNS.services[1] == std::make_tuple(String("ssm"), String("tcp"), (uint16_t)8080)));
}

void testBeginFailure() {
  MDNS = TestMDNS();
  MDNS.beginResult = false;
  Mesh mesh;
  CHECK(!mesh.begin("office", "192.0.2.1", 80));
}

void testDiscoveryDeduplicates() {
  MDNS = TestMDNS();
  Mesh mesh;
  mesh.begin("office", "192.0.2.1", 80);
  MDNS.results = {{"office", "192.0.2.1", 80}, {"bedroom", "192.0.2.2", 8080},
                  {"bedroom", "192.0.2.2", 8080}};
  mesh.scan();
  mesh.scan();
  CHECK(MDNS.queriedService == "ssm");
  CHECK(MDNS.queriedProtocol == "tcp");
  CHECK(hosts(mesh).size() == 2);
  CHECK(contains(mesh.getHosts()->next, Host("office", "192.0.2.1", 80)));
  CHECK(hosts(mesh)[0] == Host("bedroom", "192.0.2.2", 8080));
}

void testDistinctHostEndpoints() {
  MDNS = TestMDNS();
  Mesh mesh;
  MDNS.results = {{"peer", "192.0.2.2", 80}, {"peer", "192.0.2.2", 8080},
                  {"peer", "192.0.2.3", 80}, {"alias", "192.0.2.2", 80}};
  mesh.scan();
  CHECK(hosts(mesh).size() == 4);
  mesh.scan();
  CHECK(hosts(mesh).size() == 4);
}

void testEmptyScanPreservesKnownHosts() {
  MDNS = TestMDNS();
  Mesh mesh;
  mesh.addHost(Host("known", "192.0.2.2", 80));
  mesh.scan();
  CHECK((hosts(mesh) == std::vector<Host>{Host("known", "192.0.2.2", 80)}));
}

void testPlatformUpdate() {
  MDNS = TestMDNS();
  Mesh mesh;
  mesh.update();
#ifdef ESP8266
  CHECK(MDNS.updates == 1);
#else
  CHECK(MDNS.updates == 0);
#endif
}

int main() {
  return runTests({
    {"advertise services and add self", testBeginAdvertisesAndAddsSelf},
    {"report responder startup failure", testBeginFailure},
    {"deduplicate repeated discovery results", testDiscoveryDeduplicates},
    {"distinguish host endpoints", testDistinctHostEndpoints},
    {"empty scan preserves known hosts", testEmptyScanPreservesKnownHosts},
    {"platform-specific responder update", testPlatformUpdate},
  });
}
