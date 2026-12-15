# ESP32-CAM gömülü görüntü işleme API'si

Bu API, ESP32 üzerinde hesaplanan **aday hareket/kişi geçişlerini** sunar. Blob veya takip kimliği doğrulanmış insan ya da öğrenci kimliği değildir. Örnek JSON değerleri şemayı göstermek içindir; gerçek FPS, gecikme ve bellek değerleri cihazdan okunmalıdır.

## Adresler ve yanıtlar

Temel adres `http://<cihaz-ip>` (port 80), MJPEG portu 81'dir. Yapısal yanıtlar JSON'dur; `/capture`, `/api/v1/mask` JPEG, `/api/v1/debug` HTML döndürür. Hata biçimi `{"error":{"code":"invalid_config","message":"..."}}` şeklindedir. Başarılı GET/POST yanıtları 200, kalibrasyon isteği 202, geçersiz istek 400, büyük gövde 413, süresi dolmuş olaylar 410, kaynak/çerçeve yokluğu 503 döndürür. Prototipte `Access-Control-Allow-Origin: *` kullanılır; kimlik doğrulama ve HTTPS cihaz üzerinde yoktur. Güvenilir yerel ağ dışında yayınlamayın.

Port 81 akış sunucusu bu sürümde tek MJPEG istemcisini aynı anda işler. İkinci tanı sekmesi veya ikinci akış istemcisi görüntü bekleyebilir; bir canlı sekme bırakın. Port 80 API'si akış açıkken ayrı çalışır.

| Yöntem | Yol | İçerik |
| --- | --- | --- |
| GET | `/capture`, `/capture-flash` | Son kamera JPEG'i; flaşlı yol kısa süreli GPIO4 ışığı kullanır |
| GET | `:81/stream`, `:81/stream-flash` | MJPEG; flaşlı yayın en çok 30 saniye |
| GET | `/api/v1/status` | Cihaz, boot oturumu, Wi-Fi, kalibrasyon ve frame ID |
| GET | `/api/v1/occupancy` | Giriş, çıkış, aktif geçiş adayları, tahmini doluluk |
| GET | `/api/v1/tracks` | Aktif geçici takipler, kutular, hız ve durum |
| GET | `/api/v1/events?after_id=N` | Boot oturumundaki geçiş olayları |
| GET | `/api/v1/motion` | Ön plan pikseli, blob sayısı, aydınlatma değişimi |
| GET | `/api/v1/health` | Yakalama/işleme FPS, son işleme süresi, bellek ve hatalar |
| GET, POST | `/api/v1/config` | Ayarları oku/değiştir; POST kısmi JSON nesnesi kabul eder |
| POST | `/api/v1/calibrate` | Arka planı boş sahnede yeniden kalibre et |
| POST | `/api/v1/reset` | Sayaçları, aktif takipleri ve olay tamponunu sıfırla |
| GET | `/api/v1/mask` | ESP32 üzerinde üretilmiş 80×60 gri ön plan maskesi |
| GET | `/api/v1/debug` | Basit tanı sayfası; hesaplama tarayıcıda yapılmaz |
| GET | `/api/v1/requests` | Son 16 HTTP isteğinin yöntem/yol/durum/süre günlüğü |

`GET /api/v1/events` son en fazla 16 olayı, `after_id` verilirse bu ID'den sonraki en fazla 16 olayı sırayla döndürür. `next_event_id` ile devam edip tüm birikmiş olayları çekin. Tampon 32 olaydır; istenen ID artık tampondan önceyse 410 ve `oldest_available_id` döner. Reset olay tamponunu temizler ancak sonraki event ID'yi sıfırlamaz. Boot sonrası ID'ler yeniden 1'den başlar; istemci `boot_session_id` ve `event_id` çiftini kullanmalıdır. Bunlar kalıcı yoklama kaydı değildir.

## Koordinatlar ve sayaçlar

Görüntü koordinatlarında sol üst `(0,0)`, sağ alt `(1,1)`; `x` sağa, `y` aşağı artar. `bbox` dizisi `[x,y,width,height]`, `centroid` ve `previous_centroid` `[x,y]` biçiminde normalize edilir. `velocity` normalize görüntü birimi/saniyedir. `area_px` 80×60 işleme görüntüsündeki ön plan piksel sayısıdır. Sınırlar giriş yönüne göre 0–1 ekseninde ölçülür; ters yön seçildiğinde görüntü koordinatına çizilirken `1-value` kullanılır.

`estimated_occupancy = initial_occupancy + entries - exits`. Negatif değer gizlenmez; `consistent=false` olur. `validation_status=unverified` sayımın AI veya insan tarafından doğrulanmadığını belirtir. `candidate_entries` ve `candidate_exits`, geçiş aralığındaki aktif takip sayılarıdır. Takipler kaybolunca otomatik olay üretilmez. Kalibrasyon sırasında sahne boş olmalıdır; hareket kalibrasyon sonucunu bozabilir. Uzun süre aynı yerde kalan ön plan bölgeleri yaklaşık 50 işlenmiş kareden sonra yavaşça arka plana alınır; sabit duran nesne sonunda maskeden kaybolabilir.

Kamera farklı sınıfa/konuma taşındığında firmware yeniden yüklenmez: yerleştirmeden sonra kadraj boş ve kamera sabitken tanı sayfasındaki **Arka planı kalibre et** düğmesine veya `POST /api/v1/calibrate` isteğine basın. Bu işlem mevcut giriş/çıkış sayaçlarını değiştirmez; yeni oturum için ayrıca `POST /api/v1/reset` kullanın. Cihaz açıldığında da ilk `calibration_frames` kare ile kalibrasyon yapar, bu sırada sahne boş olmalıdır.

## Yapılandırma

| Alan | Varsayılan | Sınır ve anlam |
| --- | ---: | --- |
| `orientation` | `LEFT_TO_RIGHT` | `LEFT_TO_RIGHT`, `RIGHT_TO_LEFT`, `TOP_TO_BOTTOM`, `BOTTOM_TO_TOP` |
| `boundary_outside`, `boundary_inside` | `0.40`, `0.60` | 0.05–0.95; aralarında en az 0.05 |
| `roi_left`, `roi_top`, `roi_right`, `roi_bottom` | `0,0,1,1` | Normalize ROI, her eksende en az 0.1 genişlik |
| `pixel_threshold` | `28` | 2–255; arka plan fark eşiği |
| `min_blob_area` | `12` | 2–4800 işleme pikseli |
| `calibration_frames` | `20` | 2–100 işlenen kare; değişince kalibrasyon yeniden başlar |
| `max_track_distance_px` | `22` | 2–80 işleme pikseli |
| `track_timeout_ms` | `900` | 100–10000 ms |
| `initial_occupancy` | `0` | 0–1000000; bilinen başlangıç doluluğu |

Geçersiz veya bilinmeyen alanlar tüm POST isteğini 400 ile reddeder. Ayar değişikliği takipleri sıfırlar; ROI/kalibrasyon kare sayısı değişirse arka plan tekrar kalibre edilir. Ayarlar yeniden başlatmada korunmaz. `capture_resolution` ve `processing_resolution` bu sürümde yalnız okunur ve derleme sırasında belirlenir.

## İstemci örnekleri

```bash
curl http://<cihaz-ip>/api/v1/occupancy
curl 'http://<cihaz-ip>/api/v1/events?after_id=0'
curl http://<cihaz-ip>/api/v1/health
curl http://<cihaz-ip>/api/v1/mask -o mask.jpg
curl -X POST http://<cihaz-ip>/api/v1/config -H 'Content-Type: application/json' -d '{"orientation":"TOP_TO_BOTTOM","boundary_outside":0.35,"boundary_inside":0.65}'
curl -X POST http://<cihaz-ip>/api/v1/calibrate -H 'Content-Type: application/json' -d '{}'
```

```js
const base = 'http://<cihaz-ip>';
const occupancy = await fetch(`${base}/api/v1/occupancy`).then(r => r.json());
const events = await fetch(`${base}/api/v1/events?after_id=0`).then(r => r.json());
const maskUrl = `${base}/api/v1/mask`;
const streamUrl = `http://<cihaz-ip>:81/stream`;
```

Örnek doluluk yanıtı:

```json
{"device_id":"esp32-cam-01","boot_session_id":"4a90f921cc6d31a8","initial_occupancy":0,"entries":1,"exits":0,"candidate_entries":0,"candidate_exits":0,"estimated_occupancy":1,"active_tracks":1,"validation_status":"unverified","consistent":true,"uptime_ms":125000}
```

Örnek olay yanıtı:

```json
{"boot_session_id":"4a90f921cc6d31a8","oldest_available_id":1,"events":[{"device_id":"esp32-cam-01","boot_session_id":"4a90f921cc6d31a8","event_id":1,"track_id":7,"event_type":"ENTRY","direction":"LEFT_TO_RIGHT","frame_id":1824,"timestamp_ms":125430,"source":"esp32_classical_vision","validation_status":"unverified"}],"next_event_id":2}
```

## Test kapsamı ve sınırlar

### Deneysel TinyML bütünleşik firmware

`firmware/esp32_cam/hybrid_idf/` hedefi aynı kamera API'sini korur ve aşağıdaki uç nokta/alanları ekler.

| Yol/alan | Anlam |
| --- | --- |
| `GET /api/v1/inference` | `model_quantization`, `ready`, `verification_enabled`, çıkarım/hata sayısı, son çıkarım süresi (ms), tensor arena (bayt), son kişi/kişi dışı skoru, kuyruk derinliği, düşen iş sayısı ve boş bellek |
| `GET /api/v1/debug/state` | Tanı sayfası için tek istekte `status`, `occupancy`, `tracks`, `motion`, `health`, `events`, `inference` ve `requests` anlık görüntüsü |
| `/api/v1/occupancy`: `raw_object_entries`, `raw_object_exits` | Mevcut `entries` ve `exits` ile aynı ham nesne olayları |
| `/api/v1/occupancy`: `confirmed_person_entries`, `confirmed_person_exits`, `verified_occupancy` | Model tarafından kişi olarak onaylanan olayların ayrı sayacı ve tahmini doluluğu |
| `/api/v1/occupancy`: `rejected_crossings`, `uncertain_crossings`, `pending_verifications`, `expired_verifications`, `verification_enabled`, `model_ready` | Reddedilen, belirsiz, asenkron çıkarım bekleyen ve zaman aşımına uğrayan geçiş sayaçları ile doğrulama durumu |
| `/api/v1/tracks`: `classification_state`, `person_score`, `non_person_score`, `classification_source`, `last_inference_ms`, `inference_attempts`, `positive_votes`, `negative_votes`, `movement_direction`, `crossing_state` | Track bazlı semantik sınıflandırma durumu (`UNVERIFIED`, `PERSON_CANDIDATE`, `PERSON_VERIFIED`, `NON_PERSON`, `UNCERTAIN`) ve oy/skor bilgileri |
| `/api/v1/events`: `validation_status`, `person_score` | Olay başına `pending_verification`, `model_person`, `model_non_person`, `uncertain`, `verification_expired` veya `unverified`; skor kalibre edilmiş olasılık değildir |
| `GET / POST /api/v1/config` | Ek yapılandırma alanları: `verification_enabled` (bool), `person_threshold` (0.05–0.99), `non_person_threshold` (0–`person_threshold`), `inference_interval_ms`, `verification_validity_ms`, `pending_timeout_ms`, `min_positive_votes` (1–5), `roi_padding` (1.0–2.5) |

```bash
curl http://<cihaz-ip>/api/v1/inference
curl http://<cihaz-ip>/api/v1/occupancy
```

```js
const [occupancy, inference] = await Promise.all([
  fetch(`${base}/api/v1/occupancy`).then(r => r.json()),
  fetch(`${base}/api/v1/inference`).then(r => r.json()),
]);
```

Model kararları tek karelik geçiş kırpımına dayanır. Skor eşikleri geçicidir; insan/el ayrımı canlı sahnede ölçülmeden bu alanlar gerçek kişi sayımı olarak yorumlanmamalıdır.

Taşınabilir C++ çekirdek testleri sentetik karelerle boş sahne, giriş/çıkış, ters dönüş, sabit nesne, takip kaybı, birden çok ayrık nesne ve genel ışık değişimi davranışını sınar. Donanımda gerçek FPS, maskenin JPEG kodlanması, API gecikmesi, akışla eşzamanlı işleme ve gerçek kişi geçişi ayrıca doğrulanmalıdır. Üst üste binen kişiler tek blob olabilir; ortam ışığı, kamera hareketi ve kalibrasyon hatası yanlış sayım üretebilir. Yüz tanıma ve öğrenci kimliği bu firmware'de yoktur.
