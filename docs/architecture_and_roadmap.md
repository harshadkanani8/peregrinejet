# PeregrineJet Architecture & Phased Development Roadmap

## Layered Architecture (5 Layers)

1. **Core & Stream (`common.hpp`, `structures.hpp`, `exceptions.hpp`, `json.hpp`, `connection.hpp`)**
2. **Sans-I/O HTTP (`url.hpp`, `cookies.hpp`, `multipart.hpp`, `request.hpp`, `response.hpp`, `wire.hpp`)**
3. **Auth & Hooks (`auth.hpp`, `hooks.hpp`)**
4. **Transport & Pooling (`pool.hpp`, `adapter.hpp`)**
5. **Session & Top-Level API (`session.hpp`, `api.hpp`, `peregrinejet.hpp`)**

## Phased Implementation Order

- **Phase 1**: `common.hpp`, `structures.hpp`, `exceptions.hpp`, `json.hpp`, `url.hpp` + unit tests
- **Phase 2**: `multipart.hpp`, `request.hpp`, `response.hpp`, `wire.hpp` + Sans-I/O parser/serializer tests
- **Phase 3**: `cookies.hpp`, `auth.hpp`, `hooks.hpp` + cookie/digest/hook tests
- **Phase 4**: `connection.hpp`, `pool.hpp`, `adapter.hpp` + `MockAdapter` & loopback HTTPS tests
- **Phase 5**: `session.hpp`, `api.hpp` + redirect, cookie persistence, and streaming tests
- **Phase 6**: `examples/` + full `docs/` + ASan/UBSan verification
