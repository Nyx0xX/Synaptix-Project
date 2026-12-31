extends RefCounted
## The one place for the address of the login server.
## Fill in PUBLIC_HOST before a release. While it is empty, the login screen starts with this computer.

const PUBLIC_HOST: String = ""
const TEST_HOST: String = "127.0.0.1"
const PORT: int = 10001

static func host() -> String:
	return TEST_HOST if PUBLIC_HOST.is_empty() else PUBLIC_HOST
