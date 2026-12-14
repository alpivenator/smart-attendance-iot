# ESP32-CAM kişi doğrulama araştırması ve benchmark

## Sorun ve hedef

Mevcut firmware 80×60 gri karede ön plan piksellerini ve hareketli blobları bulur. Çift sınırdan geçen track için ENTRY/EXIT üretir. El de hareketli bir blob olabildiğinden sayılır. Arka plan ayrıştırma nesnenin insan olup olmadığını belirlemez. Boyut/ROI süzgeci işlem yükünü azaltabilir, ancak insan doğrulamasının yerini tutmaz.

Hedef hibrit akış: `OV2640 JPEG → tek yakalama sahibi → 80×60 gri görüntü → arka plan/maske/blob/track → adayın yüksek çözünürlüklü görüntüsü → 96×96 kişi varlığı çıkarımı → track için zamansal doğrulama → çift sınır FSM → ayrı ham ve doğrulanmış sayaçlar`. Mevcut MJPEG akışı aynı yakalama sahibinin son JPEG kopyasını kullanır. Tarayıcı yalnız ESP32 verilerini gösterir.

## İncelenen ilk model

- Kaynak: [TensorFlow Lite Micro person detection modeli](https://github.com/tensorflow/tflite-micro/blob/main/tensorflow/lite/micro/models/person_detect.tflite) ve [Espressif ESP32 örneği](https://github.com/espressif/esp-tflite-micro/tree/master/examples/person_detection).
- Mimari: Visual Wake Words veri kümesiyle eğitilmiş küçük MobileNet tabanlı **karede kişi var/yok** sınıflandırıcısı. [Eğitim açıklaması](https://github.com/tensorflow/tflite-micro/blob/main/tensorflow/lite/micro/examples/person_detection/training_a_model.md) görüntünün tamamında kişi etiketini kullanır; keyfi blob kırpımı için eğitilmiş nesne sınıflandırıcısı değildir.
- İncelenen TFLite dosyası: 300.568 bayt, SHA-256 `808cfdfc0cf3a6fa6f6fa26bfa379ea97c16d5db7334637766e39c3408502e9d`. Dosya `firmware/esp32_cam/tinyml_benchmark/main/person_detect.tflite` altında. Kaynak proje Apache-2.0 lisanslıdır; yeniden dağıtımda modelin kökeni ve ilgili lisans koşulları korunmalıdır.
- FlatBuffer şeması: girdi `[1,96,96,1]` INT8, ölçek `0.0078431377`, sıfır noktası `-1`; çıktı `[1,2]` INT8, ölçek `0.00390625`, sıfır noktası `-128`. Operatörler: 14 Conv2D, 14 DepthwiseConv2D, 1 AveragePool2D, 1 Reshape, 1 Softmax. Piksel ön işleme model belgelerine göre gri 0–255 değerini signed INT8 aralığına dönüştürmelidir; yalnız bayt kopyalamak doğru değildir. Çıktı model skorudur, kalibre edilmiş olasılık değildir.
- [Espressif ölçüm tablosu](https://github.com/espressif/esp-tflite-micro#esp-nn-integration) orijinal ESP32/240 MHz üzerinde ESP-NN ile 380 ms, referans çekirdekle 4084 ms `Invoke()` süresi bildirir. **Bunlar bu kartta veya kamera/Wi-Fi ile birlikte ölçülmedi.** Örneğin arena kapasitesi 100 KiB + ESP-NN için 60 KiB ek alan ayırır; gerçek kullanılan arena ve sistemin toplam RAM gereksinimi yalnız cihazda ölçülmelidir.
- Sürüm: benchmark ESP-IDF 5.5.3, `espressif/esp-tflite-micro=1.4.4` ve özgün `esp32` hedefini kullanır. Mevcut Arduino-ESP32 4.0.0 [TFLiteMicro'yu çekirdekten kaldırdı](https://docs.espressif.com/projects/arduino-esp32/en/latest/migration_guides/3.x_to_4.0.html). IDF bileşenini Arduino sketch'e doğrudan eklemek derlenebilir kabul edilmedi. İlk adım ayrı IDF benchmarkıdır.

## Alternatifler ve seçim sınırı

| Seçenek | Bu aşamadaki karar |
| --- | --- |
| Espressif TFLM Visual Wake Words INT8 | Orijinal ESP32 için resmi örnek ve ESP-NN ölçümü bulunduğundan **ilk benchmark adayı**. Kişi varlığı modelinin blob bazlı doğrulamaya uygunluğu henüz kanıtlanmadı. |
| Daha büyük MobileNet/YOLO dedektörleri | Orijinal ESP32 üzerinde kamera ve Wi-Fi ile bellek/gecikme kanıtı yok; ilk benchmark için seçilmedi. |
| ESP-DL hazır modelleri | [ESP-DL belgeleri](https://docs.espressif.com/projects/esp-dl/en/latest/getting_started/readme.html) özgün ESP32 için C uygulamasını desteklese de hazır örnekler ağırlıkla S3/P4 odaklı; bu kart ve model için ayrıca dönüştürme/ölçüm gerekir. |
| Mikro konuşma modelleri | Ses girdisiyle eğitilmiş olduklarından kamera insan sınıflandırması için uygun değildir. |
| Salt blob boyutu/oran filtresi | Semantik kişi sınıflandırması sağlamaz; yalnız adayları azaltmak için kullanılabilir. |

## İlişkilendirme ve güvenli sayım koşulları

İlk model görüntüde **en az bir kişi** olduğunu söyleyebilir. Aynı karede kişi ve el varsa pozitif tam kare skoru ele de atanamaz. Kırpılmış ROI kullanmadan önce aynı modelin kapı sahnesindeki gerçek kişi/el örneklerinde sınanması gerekir. ROI, özgün QVGA JPEG'den veya ayrı daha yüksek çözünürlüklü çözülmüş kareden alınmalı; 80×60 maskeye doğrudan sınıflandırma uygulanmamalıdır.

Track kimliği geçicidir. Bir çıkarım sonucu ancak başlatıldığı frame/track kimliği ve track yaşam süresiyle eşleşirse kullanılmalıdır. Geçiş çıkarımdan önce biterse olay sınırlı süre bekletilmeli; süre sonunda **belirsiz** olarak bitmeli ve doğrulanmış sayaç artmamalıdır. Model başlatılamazsa veya çıkarım hata verirse eski ham nesne olayları görünür kalabilir, ancak kişi doluluğuna aktarılmamalıdır. En az iki uygun pozitif sonuç ve ayrı kabul/ret eşikleri, gerçek sahne ölçümüne göre belirlenmelidir; keyfi sayısal güven eşiği üretim kararı değildir.

## Test ve ölçüm durumu

`tinyml_benchmark/` modeli ve tek seferlik arena ayırmayı içeren bağımsız ESP-IDF denemesidir. Sentetik orta gri girdi yalnız `Invoke()` gecikmesi, arena kullanımı ve boş bellek ölçebilir; sınıflandırma doğruluğunu ölçmez. Mevcut Arduino kaynakları değiştirilmedi. Benchmark özgün ESP32 karta yüklendi ve yazma hash'leri doğrulandı. Normal açılıştaki seri port, beklenen beş tam ölçüm kaydı yerine aynı kesilmiş log parçasını sürekli tekrarladı. Neden doğrulanmadı; bu çıktıdan çıkarım süresi, arena kullanımı veya bellek sonucu raporlanamaz. Kamera ile eşzamanlı TinyML, kişi/el karşılaştırması ve doğrulanmış sayım henüz test edilmedi. El sayımı sorunu çözülmüş değildir.

Seri ölçüm anomalisini aşmak için benchmarkın sonraki sürümüne özel 4 KB `metrics` flash bölümü ve `read_metrics.py` eklendi. Bu sürüm `esp32` hedefinde derlendi, kartta çalıştırıldı ve özel flash bölümü seri yükleyiciyle okundu. Okuma ve kameraya geri dönüş adımları [benchmark kılavuzunda](../firmware/esp32_cam/tinyml_benchmark/README.md).

| Gerçek ESP32-D0WD-V3 benchmark ölçümü | Sonuç |
| --- | ---: |
| Model | 300.568 bayt |
| Arena ayrılan / kullanılan | 196.608 / 98.776 bayt |
| Boş iç RAM, başta / arena kurulumundan sonra | 286.560 / 286.560 bayt |
| Boş PSRAM, başta / arena kurulumundan sonra | 4.192.024 / 3.995.412 bayt |
| Beş `Invoke()` süresi | 784170, 784166, 784160, 784160, 784159 µs |
| Beş `Invoke()` durumu | Hepsi `kTfLiteOk` |

Ölçüm 240 MHz özgün ESP32, ESP-NN etkin, yalnız sentetik tek renkli 96×96 girdiyle alındı. Kamera, Wi-Fi, JPEG çözme ve klasik sayım bu benchmark imajında çalışmıyordu. Çıktı `[-86,86]` modelin bu tek renkli sentetik girdisine aittir; gerçek kişi sınıflandırması veya doğruluk sonucu değildir. İç RAM değeri yalnız arena kurulumu öncesi/sonrası anlık boş bellek bilgisidir; çıkarım sırasında tepe kullanım ölçülmedi. Bu veri, bütünleşik sistem performansını kanıtlamaz.

## Kontrollü kamera örnekleri

Kamera tanı sayfası açıkken aynı ESP32-CAM'den 3 boş sahne, 5 el ve 4 insan görüntüsü toplandı. Sonraki boş kare yanlış etiketli olacağından çıkarıldı. İnsan karelerinin baş/yüz bölgesi kırpıldı. 96×96 gri INT8 girdiler yerel, Git tarafından yok sayılan deney dosyasına yazıldı; JPEG'ler silindi. Model kaynak dosyası değiştirilmedi. PC'de LiteRT ile yapılan ön kontrolde eski modelin geçersiz 1D bias quantization ekseni yalnız bellekte düzeltilerek açıldı; bu düzeltme ESP32 dosyasına veya çıkarımına uygulanmadı.

| ESP32 üzerindeki model kişi skoru | Aralık | Örnek |
| --- | ---: | ---: |
| Boş sahne | 0,445–0,461 | 3 |
| El ve kol | 0,301–0,398 | 5 |
| Baş bölgesi çıkarılmış insan | 0,727–0,773 | 4 |

On iki `Invoke()` çağrısının tümü `kTfLiteOk` döndü; bu deney imajında tek örnek gecikmesi 670515–671599 µs olarak kaydedildi. Skorlar INT8 Softmax çıktısından `(q + 128) / 256` ile çözüldü; kalibre edilmiş olasılık değildir. Bu, **aynı sahnede 12 durağan karelik** bir ayrım gözlemidir.

## Hibrit ESP32-CAM bütünleşik mimari (`hybrid_idf`)

İlk senkron entegrasyonda iki kritik sorun saptandı ve giderildi:
1. **INT8 girdi nicemleme hatası**: `person_detect.tflite` girdi tensörü ölçeği `1/127.5` (`0.0078431377`) ve `zero_point = -1` değerlerine sahiptir; yani `[0,255]` gri pikseller doğrudan `gray / scale` ile bölünürse `gray >= 1` olan her piksel `+127` değerine doyarak modele tek renk beyaz görüntü verir. Düzeltilmiş kodda her piksel önce `(gray - 127.5) / 127.5` ile `[-1,+1]` aralığına normalize edilip `input->params.scale` ve `zero_point` ile nicemlenir.
2. **Senkron çıkarımın kamera/akışı kilitlemesi ve tanı sayfası darboğazı**: Çıkarım `camera_loop` içinden çıkarılıp **Core 0 üzerinde ayrı asenkron FreeRTOS görevine (`tinyml_worker`, öncelik 1)** ve önceden ayrılmış 4 yuvalı PSRAM kuyruğuna taşındı. `camera_loop` Core 1'de (öncelik 2) 8–10 FPS çalışmayı sürdürürken, Core 0'daki Wi-Fi (23), LWIP (18) ve HTTP sunucuları (5) çıkarım görevini kesebilir. `CONFIG_LWIP_MAX_SOCKETS` 10'dan 16'ya çıkarıldı, Wi-Fi bağlantısı kurulduktan sonra `esp_wifi_set_ps(WIFI_PS_NONE)` uygulandı ve tanı sayfası 8 sıralı istek yerine tek `GET /api/v1/debug/state` + bağımsız ~350 ms maske döngüsüne geçirildi.

```mermaid
flowchart LR
    CAM["OV2640 QVGA JPEG"] --> C1["Core 1: camera_vision (prio 2)"]
    C1 -->|"Son JPEG kopyası"| S81["Port 81: MJPEG /stream"]
    C1 -->|"1/4 JPEG -> 80x60 gri"| CV["Arka Plan Farkı + Maske + Blob + Centroid Takip + Çift Sınır FSM"]
    CV -->|"Ham olaylar + pending_verification"| STATE["Paylaşılan vision::Core (g_vision_mutex)"]
    C1 -->|"Aday JPEG + ROI kutusu (4 yuvalı PSRAM kuyruğu)"| C0["Core 0: tinyml_worker (prio 1)"]
    C0 -->|"Tam QVGA RGB888 -> bilineer kare ROI (120..240 px) -> 96x96 INT8"| TFLM["TFLM + ESP-NN (person_detect.tflite)"]
    TFLM -->|"Track sınıflandırma + olay doğrulama"| STATE
    STATE --> API["Port 80: HTTP JSON API + /api/v1/mask + /api/v1/debug/state"]
    API --> UI["Tarayıcı Tanı Arayüzü (yalnız görselleştirme)"]
```

### Canlı ESP32-D0WD-V3 bütünleşik ölçümleri (2026-12-14)

- **Host yazılım testleri**: `tests/test_esp32_vision.cpp` (`g++ -std=c++17 -Wall -Wextra -Werror`) — ham giriş/çıkış, ters dönüş, çoklu nesne, ışık değişimi, `pending_verification`, zaman aşımı (`verification_expired`), çoklu oy (`min_positive_votes=2`), bayat track reddi ve eşik doğrulaması testleri geçti.
- **Derleme**: ESP-IDF 5.5.3 + Arduino-ESP32 4.0.0 + `esp-tflite-micro` 1.4.4 (`esp32` hedefi), `esp32_hybrid_vision.bin` = `0x178930` bayt (app bölümünde %62 boş alan).
- **Gerçek kart (`boot_session_id=e55ae1f32e69bff5`, ~258 s kesintisiz çalışma, canlı MJPEG + tanı sayfası açıkken)**:

| Metrik | Ölçülen değer |
| --- | ---: |
| Klasik yakalama / işleme FPS | `8,71–9,23 FPS` |
| Yakalama / çözme / taşma hataları | `0 / 0 / 0` |
| Toplam TinyML çıkarımı / hata / düşen iş | `187 / 0 / 0` |
| Eşzamanlı TinyML çıkarım süresi (kamera + Wi-Fi aktifken) | `932–1023 ms` |
| Tensor arena kullanımı | `98.788 bayt` |
| Boş iç SRAM / PSRAM | `~103–127 KiB` / `2.921.180 bayt` (~2,79 MiB) |
| Boşta Wi-Fi ping / `/api/v1/status` TTFB | `8,4 ms` / `15 ms` |
| ESP32 içi `/api/v1/debug/state` ve `/api/v1/mask` işlem süresi | `11–19 ms` / `10–14 ms` |

Aynı oturumda kaydedilen canlı olaylar:
- `event_id=1` (`ENTRY`, `track_id=42`): `model_person`, `person_score=0.7363` → `confirmed_person_entries=1`.
- `event_id=2` (`ENTRY`, `track_id=68`): `uncertain`, `person_score=0.6484` (0,65 eşiğinin hemen altında).
- `event_id=3` (`EXIT`, `track_id=68`): `model_non_person`, `person_score=0.4180` → `rejected_crossings=1` (`verified_occupancy` değişmedi).
- Canlı takiplerde kişi track'i `PERSON_VERIFIED` (`0.64–0.77`), küçük/kişi dışı bloblar `NON_PERSON` (`0.21–0.45`) skorları üretti.

### Kalan sınırlamalar ve sonraki iyileştirmeler

- Etiketli zemin gerçekli (ground-truth) tekrarlı el/insan geçiş tablosu (ör. 10 el + 10 insan geçişi) henüz ayrı bir deney oturumu olarak kaydedilmemiştir; bu nedenle genel doğruluk yüzdesi iddia edilmez.
- Visual Wake Words modeli 96×96 gri karede tam kişi varlığı için eğitilmiştir; çok kısmi görünümde (ör. yalnız omuz/bacak) veya sınırda skorlarda (`~0.60–0.65`) eşik ayarı (`POST /api/v1/config`) veya daha ileri aşamada Raspberry Pi Zero 2 W üzerinde hafif nesne dedektörü değerlendirilmelidir.
- Eşzamanlı yükte çıkarım ~0,93–1,02 sn sürdüğünden hızlı geçişlerde `min_positive_votes=1` pratik varsayılandır; çoklu oy (`min_positive_votes=2`) daha yavaş kapı geçişlerinde kullanılmalıdır.
- Öğrenci kimliği tanıma ve biyometrik yoklama bu aşamada bilinçli olarak uygulanmamıştır (gelecek Raspberry Pi aşaması).
