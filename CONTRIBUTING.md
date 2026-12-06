# Contributing

**English** · Polski niżej

Issues and pull requests are welcome, in English or Polish.

- **Privacy first.** Do not paste raw telegrams, meter or overlay IDs, AES keys, broker addresses or
  passwords in public issues. Replace them with examples (`12345678`, `192.0.2.10`).
- **Security problems:** use GitHub "Report a vulnerability" (private), see `SECURITY.md`.
- **Hardware findings:** give the evidence status (MEASURED, DATASHEET, OBSERVED, INFERRED, UNVERIFIED)
  and how you got it. A photo or a datasheet function is not a measured connection.
- **Before a pull request:** run the host tests and change the Polish and English documents together.
  The tests need `gcc`, Python 3 with `pytest` and `tclsh` (without `tclsh` one monitor test is skipped).

```bash
make -f firmware/Makefile test-wmbus
python3 -m pytest -q tools/tests
make -f firmware/Makefile gateway        # SDCC 3.8+, if you change the firmware
```

- Never add steps that erase or flash a board to scripts or CI. A person does them by hand.

---

Zgłoszenia i pull requesty mile widziane, po polsku albo po angielsku. Nie wklejaj surowych telegramów,
numerów wodomierzy, kluczy ani adresów. Problemy bezpieczeństwa zgłaszaj prywatnie (`SECURITY.md`).
Przed pull requestem uruchom testy i zmień dokumenty PL i EN razem.
