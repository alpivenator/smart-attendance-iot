# Yerel yazılım geliştirme

## Bağımlılıklar

```bash
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements-dev.txt
```

Geliştirme ortamında hem kamera penceresi hem sunucu çalışır. Pi için yalnız `requirements-edge.txt`, sunucu için yalnız `requirements-server.txt` kurulmalıdır. Aynı sanal ortamda `opencv-python` ve `opencv-python-headless` paketlerini birlikte kurmayın.

## Kamera ve sayım

```bash
.venv/bin/python -m src.camera 0 --frames 10 --width 640 --height 480 --fps 15
.venv/bin/python -m src.counting 0 --show --frames 600 --roi 0.2 0.1 0.8 0.9 --line 0.5
.venv/bin/python -m src.counting test.avi --debug-video debug.avi
```

`0` dahili kamera, dosya yolu kayıtlı video, `http://.../stream` MJPEG kaynağıdır. `q` canlı debug penceresini kapatır. ROI ve geçiş çizgisi kamera yerleşimine göre ayarlanır. Gerçek kişi doğruluğu için giriş, çıkış, bekleme, geri dönüş, örtüşen kişiler ve ışık değişimi içeren etiketli kayıt gerekir.

## Sunucu ve cihaz simülatörü

Sunucu ortamında üç gizli değeri ayarlayın: `SMART_ATTENDANCE_DEVICE_TOKEN`, `SMART_ATTENDANCE_ADMIN_PASSWORD_HASH` (Werkzeug `generate_password_hash` çıktısı) ve `SMART_ATTENDANCE_SECRET_KEY`. Değerleri depoya veya kabuk geçmişine kaydetmeyin. Veritabanı yolu için isteğe bağlı `SMART_ATTENDANCE_DB` kullanılır; varsayılan yol `data/attendance.sqlite3` ve Git tarafından yok sayılır.

```bash
.venv/bin/python -m src.web
.venv/bin/python -m src.edge --server-url http://127.0.0.1:8000 --events 2
```

Komutları ayrı terminallerde çalıştırın. Panel `http://127.0.0.1:8000/` adresindedir. Simülatör kendi SQLite kuyruğuna olay ekler, sunucuya yollar ve gönderilemeyenleri sonraki çalıştırmada yeniden dener. Görüntü sayımı olaylarını göndermek için `src.counting` komutuna `--server-url http://127.0.0.1:8000 --device-id sim-laptop` eklenir. `SMART_ATTENDANCE_DEVICE_TOKEN` her iki süreçte aynı olmalıdır. Geliştirme bilgisayarından gelen olaylar panelde simüle olarak görünür.

## Kontrollü yüz eşleştirme prototipi

`src.recognition` sunucu modülüdür; Pi üzerinde çalıştırılmaz. Gönüllü izni olan yerel görüntülerle, kalibre edilmiş eşik vererek deneyin:

```bash
.venv/bin/python -m src.recognition --consent --threshold 0.8 --enroll 1 data/volunteer.jpg --query data/query.jpg
```

Örnek eşik bir başlangıç parametresidir; doğruluk ölçümü veya üretim için onay anlamına gelmez. Algılanan yüz sayısı bir değilse sonuç `unknown` olur. Eşleşme eşiği altında kalan yüz de `unknown` olur. Prototip HOG tanımlayıcılarını yalnız bellekte tutar. Katılım kaydı veritabanında `(session_id, student_id)` ile tekildir. Gerçek öğrenci fotoğrafları izin olmadan kullanılmaz.

## API sözleşmesi

`POST /api/events` ve `POST /api/heartbeat` cihaz belirteci ister: `Authorization: Bearer <token>`. Olay örneği:

```json
{
  "event_id": "c5b4e41d-0d7e-4b70-86d0-b495873bd5d4",
  "device_id": "sim-laptop",
  "event_type": "enter",
  "timestamp": "2026-12-08T12:00:00+00:00",
  "track_id": 12,
  "total_entered": 1,
  "total_exited": 0,
  "occupancy": 1,
  "simulated": true
}
```

`event_id` tekrar gelirse aynı veri için `200 duplicate`, farklı veri için `409`; ilk kayıt `201 created` döner. Zaman damgası saat dilimi içermelidir. `track_id` yalnız geçici izleme kimliğidir, öğrenci kimliği değildir. `GET /api/occupancy` cihaz belirteciyle son fiziksel sayımları verir. `GET /api/attendance` panel oturumu ister. Fiziksel sayı yoklama kaydı üretmez.

## Testler

```bash
.venv/bin/python -m unittest discover -s tests -v
```

Sentetik hareket, MJPEG yeniden bağlantı, API yetkilendirme, olay tekilliği, ağ kesintisinden sonra kuyruk gönderimi, yoklama tekilliği ve SQLite yedek anlık görüntüsü test edilir. Gerçek ESP32-CAM, Raspberry Pi, gönüllü yüz verisi ve internet dağıtımı test edilmiş sayılmaz.
