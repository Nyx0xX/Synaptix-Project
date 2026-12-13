# Adding Worlds

AuthServer connects to PostgreSQL for accounts and sessions. It does not open an
MSSQL connection to `RF_World`. The ZoneServer opens its own world database using
the database name and host delivered by AuthServer in the registration reply.

In **Worlds > Add World**, enter the ZoneServer's exact `WorldName`, the
player-facing IPv4 address and TCP port, and the world database name and host.
The panel appends to the daemon's `[[worlds]]` configuration and gives the new
world the next code. Existing sessions and world codes are not changed. It
rejects duplicate names (case-insensitive) and duplicate game endpoints. It
also refuses to overwrite world entries edited on disk after daemon startup.

The game gate is **not** the private AuthServer account/zone listener (`29000`
by default). The ZoneServer initiates that connection from an allowed IP and
must send `OpenWorld` and then `StartWorld` before clients can select it. A
stored `gate` is the address advertised to game clients, not a change to the
ZoneServer's listener. It may point to a port forwarded to the native
listener (`27780`). If no `gate` is configured for an existing world, AuthServer
uses that world's `StartWorld` endpoint once it registers. An advertisement
colliding with another world's endpoint is not brought into service.
Configure explicit gates for existing worlds if you need duplicate detection
against them before their first registration.

Configure firewall rules, forwarding, and the world database separately; Add
World does not provision a ZoneServer, alter any allowlist, or create an MSSQL
database. The Launcher gets the list from AuthServer, not `remote.json` gates.
There is no fixed five-world limit; the registry preserves contiguous `u8`
codes and rejects additions that would overflow the legacy world list's count
or packet size. This is separate from the player capacity of each world.
