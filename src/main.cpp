#include "proxy_server.h"

int main() {
    ProxyServer server("127.0.0.1", 8000);
    return server.run();
}
