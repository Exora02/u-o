"""Hello World, version compliquée.

Le message est chiffré (César), puis décodé lettre par lettre
et affiché avec une animation façon « machine à écrire ».
"""

import sys
import time
from dataclasses import dataclass
from typing import Iterator


@dataclass
class Cesar:
    decalage: int

    def _decaler(self, texte: str, sens: int) -> str:
        resultat = []
        for c in texte:
            if c.isalpha():
                base = ord("A") if c.isupper() else ord("a")
                resultat.append(chr((ord(c) - base + sens * self.decalage) % 26 + base))
            else:
                resultat.append(c)
        return "".join(resultat)

    def chiffrer(self, texte: str) -> str:
        return self._decaler(texte, +1)

    def dechiffrer(self, texte: str) -> str:
        return self._decaler(texte, -1)


def machine_a_ecrire(texte: str, delai: float = 0.08) -> Iterator[str]:
    """Renvoie le texte morceau par morceau, en grandissant."""
    for i in range(1, len(texte) + 1):
        yield texte[:i]
        time.sleep(delai)


def main() -> None:
    cesar = Cesar(decalage=13)
    secret = cesar.chiffrer("Hello, World!")
    print(f"Message chiffré : {secret}")

    clair = cesar.dechiffrer(secret)
    for etape in machine_a_ecrire(clair):
        sys.stdout.write(f"\rMessage décodé : {etape}")
        sys.stdout.flush()
    print()


if __name__ == "__main__":
    main()
