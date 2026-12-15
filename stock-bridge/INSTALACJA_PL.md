# FHS PRO v1.1.1 · konfiguracja Snapmaker U1

[English](README.md) · [Pliki wydania](https://github.com/wlodeka/Filament_HUB_Station/releases/tag/v1.1.1)

Oba tryby korzystają z tego samego firmware GUITION. Połącz stację z Wi-Fi i wpisz adres Spoolmana. Przy aktualizacji stacji wyeksportuj ustawienia, wybierz **Firmware i OTA → firmware.bin** i pozostaw zasilanie do restartu.

## PAXX12 · połączenie bezpośrednie

1. W FHS i SpoolLink drukarki ustaw ten sam serwer Spoolmana. W **Spoolman Tag Storage** wybierz **Card UIDs**. Nie zweryfikowano opcji Spoolman native tags.
2. Sprawdź mapowanie AFC-Lite. Do przypisywania przez NFC ustaw **RFID External** w Firmware Config.
3. W WebPanelu FHS otwórz **Snapmaker U1**, włącz integrację, wybierz **PAXX12**, wpisz adres Moonrakera, np. `http://printer.local:7125`, włącz przypisywanie PAXX12 i zapisz. Sprawdź widok czterech głowic. Dodatkowy kontener nie jest potrzebny.

## STOCK · fabryczny firmware U1

**Nie musisz zmieniać oprogramowania drukarki.** Sprawdzony profil to U1 2.2.0.262 Public Beta z Moonrakerem 2.2.0. Zainstaluj Bridge raz na serwerze Docker ARM64 lub AMD64 z dostępem do U1 i Spoolmana. Używaj zaufanej sieci lokalnej. Nie wystawiaj portu 8095 do Internetu ani przez wspólny serwer proxy.

Rozpakuj `stock-bridge-v1.1.1.zip`. Zastąp przykłady własnymi adresami.

| Parametr | Wartość |
|---|---|
| U1_URL | Adres Moonrakera U1 z portem, np. `http://printer.local:7125` |
| SPOOLMAN_URL | Adres Spoolmana używany w FHS, np. `http://inventory.local:7912` |
| FHS_CLIENT_IPS | Stały adres IP GUITION bez portu. Po przecinku można dodać IP komputera do diagnostyki. |

**Compose** — W folderze stock-bridge skopiuj `.env.example` jako `.env`. Uzupełnij trzy wartości i wykonaj `docker compose up -d`. Opcjonalnie FHS_LISTEN_IP ogranicza nasłuch do adresu LAN serwera. U1_API_KEY podaj tylko wtedy, gdy drukarka tego wymaga. Jeżeli Bridge łączy się z tym samym serwerem Spoolmana przez inny adres, w FHS_SPOOLMAN_URL wpisz adres używany przez FHS.

**Portainer** — W Docker Standalone wybierz **Stacks → Add stack → Web editor**. Wklej zawartość portainer.yaml, dodaj trzy zmienne z tabeli i wybierz **Deploy the stack**. Obie metody używają obrazu `ghcr.io/wlodeka/fhs-stock-bridge:v1.1.1`, trwałego wolumenu stock-bridge-data i automatycznego restartu, o ile kontenera nie zatrzymano ręcznie.

W FHS otwórz **Snapmaker U1**, włącz integrację, wybierz **STOCK**, wpisz adres Bridge, np. `http://bridge.local:8095`, i zapisz. Na dozwolonym komputerze dopisz do adresu `/v1/diagnostics`. Przy gotowej drukarce sprawdź environment=stock, motion_online=true, inventory=true i accounting_active=true.

## Przypisywanie i zmiana trybu

Na GUITION dotknij ID przy głowicy albo wybierz szpulę po ID na ekranie głównym i dotknij Przypisz. W WebPanelu wybierz Przypisz po ID. Sprawdź głowicę, numer i filament, następnie potwierdź. Nie potrzeba ważenia ani tagu. Przy NFC użyj jednoznacznego powiązania Card UIDs i przytrzymaj tag przy czytniku. Jeśli wynik jest niepewny, sprawdź stan drukarki przed ponowieniem.

Po zmianie firmware U1 wybierz odpowiedni tryb w FHS. Oba adresy pozostają zapisane. Nie zatrzymuj kontenera. Nie trzeba edytować .env ani używać terminala. Przy integracji natywnej Bridge zawiesza własne rozliczenia (environment=native, accounting_active=false). Przy braku połączenia lub niejednoznacznym rozpoznaniu czeka na potwierdzenie STOCK. Używaj jednej instancji na drukarkę i jednego mechanizmu naliczania.

## Aktualizacja istniejącej instalacji

Poczekaj na zakończenie wydruku i rozliczenia. Zachowaj poprzednią wersję, katalog, nazwę projektu, .env, adresy i wolumen. Nie używaj `down -v`. W standardowej instalacji Compose na Linuksie umieść ZIP obok dotychczasowego compose.yaml. Pozostaw usługę uruchomioną. W tym katalogu wykonaj poniższe polecenia z dostępnym programem unzip.

```sh
umask 022
unzip -jo stock-bridge-v1.1.1.zip stock-bridge/update.sh -d . &&
sh ./update.sh
```

Skrypt tworzy kopię ustawień i SQLite, sprawdza jej spójność, przywraca umask 022 i prawa 0644 plików aplikacji. W razie błędu przerwij. Jeśli używasz własnych opcji projektu, zachowaj je przez COMPOSE_PROJECT_NAME i COMPOSE_FILE. W Portainerze zatrzymaj usługę na czas kopii stosu i wolumenu, zmień obraz w **tym samym stosie**, zachowaj zmienne i wolumen, po czym wdróż ponownie. W STOCK sprawdź historię i głowice. Dotychczasowe enabled działa automatycznie. Jawne observe pozostaje trybem diagnostycznym.
