# Security

- The repository contains no keys or passwords. Your MQTT account goes to
  `/etc/apator-gateway/mosquitto_pub` (mode 0640, outside git). Use TLS (`--cafile`) on the broker.
- Addresses in the documentation (`192.0.2.x`) and IDs (`12345678`) are examples (RFC 5737). Use your own.
- Read only your own meters. The AES key of an overlay belongs to its operator.
- Removing the readout protection erases the factory firmware. The scripts never do it: a person does it by hand.

Report a vulnerability through GitHub "Report a vulnerability" (private), not a public issue.

---

# Bezpieczeństwo (PL)

- Repo nie zawiera kluczy ani haseł. Konto MQTT wpisz w `/etc/apator-gateway/mosquitto_pub` (0640, poza git).
  Na brokerze używaj TLS (`--cafile`).
- Adresy (`192.0.2.x`) i identyfikatory (`12345678`) w dokumentacji są przykładowe (RFC 5737).
- Odczytuj tylko własne wodomierze. Klucz AES nakładki należy do jej operatora.
- Usunięcie ROP kasuje fabryczny firmware. Skrypty nigdy tego nie robią: robi to człowiek, ręcznie.

Podatność zgłoś przez GitHub „Report a vulnerability” (prywatnie), nie przez publiczne issue.
