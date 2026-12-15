# ESP32-CAM firmware

Bu firmware AI Thinker pin dizilimli OV2640 ESP32-CAM için hazırlanmıştır. Kamera QVGA (320×240) JPEG yakalar. Tek FreeRTOS görevi kareleri alır, son JPEG'i akış ve tek kare uçları için paylaşır, 1/4 ölçekli JPEG çözümüyle 80×60 gri görüntüyü ESP32 üzerinde işler. Arka plan farkı, gürültü eleme, bağlı bileşenler, centroid takibi ve çift sınır geçişi istemci bağlı değilken de çalışır. PSRAM gereklidir; SD kart kullanılmaz.

Bu aşamadaki geçişler hareketli nesne adaylarıdır; el de sayılabilir. Ayrı [TinyML benchmarkı](tinyml_benchmark/README.md) ve [model araştırması](../../docs/esp32-tinyml.md) insan doğrulaması için hazırlanmıştır. Benchmark kartta çalıştırıldı ve ölçümler özel flash bölümünden alındı; model mevcut kamera firmware'ine entegre edilmedi.

## Çalışan sürümü koruma

Önceki kamera/akış kaynaklarının gizli Wi-Fi bilgisi içermeyen kopyası `known_good_2026_12_14/` klasöründedir. Güncel özerk sayım firmware'i kartta görüntü ve API açısından doğrulandı; insan sınıflandırması henüz bu firmware'de yoktur.

## Yerel ayarlar ve derleme

`esp32_cam/wifi_config.example.h` dosyasını `esp32_cam/wifi_config.h` olarak kopyalayıp yerel 2,4 GHz ağ bilgilerini girin. Dosya Git tarafından yok sayılır; derlenmiş imaj da ağ parolasını içerdiğinden paylaşılmamalıdır. Kart profili `esp32:esp32:esp32cam`, kullanılan Arduino ESP32 çekirdeği 4.0.0'dır.

```bash
arduino-cli compile --fqbn esp32:esp32:esp32cam firmware/esp32_cam/esp32_cam
g++ -std=c++17 -Wall -Wextra -Werror -Ifirmware/esp32_cam/esp32_cam tests/test_esp32_vision.cpp firmware/esp32_cam/esp32_cam/vision_core.cpp -o /tmp/test_esp32_vision
/tmp/test_esp32_vision
```

`camera_settings.h` içinde JPEG kalite değeri (0–63, küçük değer daha yüksek kalite), kamera kare aralığı ve cihaz kimliği ayarlanır. QVGA yakalama ile 80×60 işleme çözünürlüğü şu sürümde derleme zamanı sabitidir. Bunları değiştirmek için çözme ölçeği ve `vision_core.h` boyutları birlikte uyarlanmalıdır. ROI ve algoritma eşikleri HTTP API ile değiştirilebilir.

## Yükleme

Kart modeli, besleme gerilimi ve seri port yüklemeden hemen önce doğrulanmalıdır. USB-TTL `TXD→U0R`, `RXD→U0T`, `GND→GND`, kart `GPIO0→GND` bağlanır; ardından RST'ye basılır. Seri sinyal seviyesi 3,3 V olmalıdır. Kartın 5 V ve 3,3 V besleme pinleri farklıdır; uygun ve kararlı güç kaynağı kullanılmalıdır. Önceki kart 5 V girişinden çalışmamış, USB-TTL 3,3 V çıkışı ile açılmıştır; bunun nedeni veya yük altındaki kararlılığı doğrulanmamıştır.

```bash
arduino-cli upload -p /dev/ttyUSB0 --fqbn esp32:esp32:esp32cam firmware/esp32_cam/esp32_cam
```

Yüklemeden sonra `GPIO0→GND` köprüsünü söküp RST'ye basın. 115200 baud seri çıktıdan IP'yi okuyun. Başlangıç kalibrasyonunda görüş alanı yaklaşık 20 işlenen kare boyunca boş kalmalıdır. `http://<ip>/api/v1/debug` tanı sayfası, `http://<ip>/capture` JPEG, `http://<ip>:81/stream` MJPEG yayını verir. `/capture-flash` kısa flaşlı kare, `:81/stream-flash` en çok 30 saniye flaşlı yayın verir. Flaş güç tüketimini artırır.

API ve örnek istemci istekleri: [ESP32 API kılavuzu](../../docs/esp32-api.md). Bu prototip yalnız güvenilir yerel ağ içindir; kimlik doğrulama yoktur ve cihaz internete doğrudan açılmamalıdır.
