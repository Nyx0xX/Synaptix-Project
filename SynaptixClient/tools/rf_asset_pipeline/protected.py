"""Generated files that no converter command may write: the remastered Crag Mine map."""

from __future__ import annotations

from pathlib import Path

PROTECTED_NAMES = frozenset({"resources.glb", "resources_environment.json"})


class ProtectedFileError(PermissionError):
    pass


def is_protected(path: Path | str) -> bool:
    # Windows ignores case and trailing dots or spaces, so the comparison does too.
    # Tests hand the writers an in-memory target; one without a name cannot be a protected file.
    name = Path(path).name if isinstance(path, str) else getattr(path, "name", "")
    return name.rstrip(" .").casefold() in PROTECTED_NAMES


def refuse(path: Path | str) -> None:
    if is_protected(path):
        raise ProtectedFileError(f"Refusing to write the protected remaster file '{path}'.")


def is_protected_map(map_name: str) -> bool:
    return is_protected(f"{map_name.rstrip(' .')}.glb")
