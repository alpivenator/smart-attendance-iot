# ESP32-CAM Hibrit Klasik CV + TinyML Firmware (`hybrid_idf`)

Bu hedef mevcut ESP32-CAM kamera, klasik görüntü işleme ve HTTP API kaynaklarını ESP-IDF 5.5.3 içinde Arduino-ESP32 4.0.0 ve TensorFlow Lite Micro (`esp-tflite-micro` 1.4.4, ESP-NN etkin) ile birlikte derler. Ayrı benchmark (`../tinyml_benchmark/`) ve önceki çalışan kamera yedeği (`../known_good_2026_12_14/`) korunur.

```bash
. /home/eren/.local/esp-idf-v5.5.3/export.sh
cd firmware/esp32_cam/hybrid_idf
idf.py build
```

Wi-Fi ayarları yalnız Git dışında tutulan `../esp32_cam/wifi_config.h` dosyasından alınır. `build/` altındaki ikili dosya ağ bilgilerini içerir; paylaşılmamalıdır. Yüklemeden hemen önce gerçek kart ve seri port (`/dev/ttyUSB0`) doğrulanmalıdır.

## Mimari ve FreeRTOS görev ayrımı

- **Core 1 (`camera_vision`, öncelik 2)**: OV2640 QVGA JPEG yakalama, `:81/stream` için son JPEG kopyalama, 1/4 ölçekli 80×60 gri çözme, arka plan farkı, blob bulma, centroid takip ve çift sınır geçiş FSM'si. Çıkarım için kamera görevi **duraklamaz**; aday kare önceden ayrılmış PSRAM havuzuna (<0,5 ms) kopyalanıp kuyruğa bırakılır ve `esp_camera_fb_return()` hemen çağrılır.
- **Core 0 (`tinyml_worker`, öncelik 1)**: Sınırlı kuyruktan (`4` PSRAM yuvası) gelen kareyi tam QVGA RGB888 çözer, sınır taşması/kenar bulaşması olmadan kare ROI kırpımı (`min 120×120`, `max 240×240`, bilineer örnekleme) alır, `[0,255]` gri değerini `[-1,+1]` aralığına normalize edip `input->params.scale` ve `zero_point` ile INT8 tensöre nicemler (`person_detect.tflite`) ve `Invoke()` çalıştırır. Core 0 üzerindeki Wi-Fi (öncelik 23), LWIP (18) ve HTTP sunucuları (5) çıkarım görevini kesebilir; böylece kamera akışı ve API yanıtlı kalır.

## Doğrulama yaşam döngüsü ve eşikler

- Geçiş oluştuğunda ham sayaç (`raw_object_entries`/`raw_object_exits`) güncellenir; doğrulama etkinse olay `pending_verification` durumuna alınır ve doğrulanmış sayaç hemen değişmez.
- Çalışan görev sonucu döndüğünde olay `model_person`, `model_non_person`, `uncertain` veya süre aşımında (`pending_timeout_ms`) `verification_expired` durumuna geçer. Her onaylı olay doğrulanmış sayacı en çok bir kez değiştirir.
- Varsayılan geçici eşikler (`person_threshold=0.65`, `non_person_threshold=0.45`, `min_positive_votes=1`) `/api/v1/config` üzerinden canlı ayarlanabilir ve `verification_enabled=false` ile yalnız klasik CV moduna geçilebilir. Model skoru kalibre edilmiş olasılık değildir; canlı el/insan geçiş testleri kart üzerinde ayrı ayrı ölçülmelidir.

## API ve tanı sayfası

- Mevcut tüm `/api/v1/*` uç noktaları korunur.
- `GET /api/v1/debug/state` tanı sayfası için tek HTTP isteğinde durum, doluluk, takipler, hareket, sağlık, olaylar, çıkarım telemetrisi ve istek günlüğünü döner.
- `/api/v1/debug` ön plan maskesini ayrı bir zincirli döngüyle (~350 ms aralıkla) yeniler, MJPEG akışını kesilince otomatik yeniden bağlar, track kutularını sınıflandırma durumuna göre renklendirir ve Klasik / Hibrit mod anahtarı sunar.
