# Özgün ESP32 TinyML benchmarkı

Bu ayrı ESP-IDF projesi Visual Wake Words kişi varlığı modelini **sentetik orta gri görüntüde** çalıştırıp arena ve çıkarım süresini ölçer. Kamera, Wi-Fi, insan/el ayrımı veya giriş/çıkış sayımı bu imajda yoktur. Ana kamera firmware'i `../esp32_cam/` altında kalır.

Model dosyası ve seçim gerekçesi: [TinyML araştırması](../../../docs/esp32-tinyml.md). ESP-IDF 5.5.3, `esp32` hedefi ve Espressif TFLM 1.4.4 kullanılır. `idf_component.yml` bileşeni indirir. Derleme:

```bash
. /home/eren/.local/esp-idf-v5.5.3/export.sh
idf.py set-target esp32
idf.py build
```

Yalnız doğrulanmış ESP32-CAM portu ve doğru besleme/yükleme köprüsüyle test edilir. Benchmark mevcut flash uygulamasını **geçici olarak değiştirir**. Çalışan kamera imajını geri yüklemek için ana firmware kaynakları ve yerel `wifi_config.h` korunmalıdır. Seri portu yeniden doğruladıktan sonra:

```bash
idf.py -p /dev/ttyUSB0 flash
idf.py -p /dev/ttyUSB0 monitor
```

İmaj, model boyutunu, arena kapasitesini ve gerçekten kullanılan baytları, INT8 tensör parametrelerini, 5 çıkarımın mikro saniye cinsinden süresini ve boş iç SRAM/PSRAM değerlerini seri porta yazar. Girdi sentetik olduğundan çıktı skorları sınıflandırma başarısı sayılmaz. Gerçek kamera, yayın ve çoklu görev yükündeki hız ayrıca ölçülmelidir.

USB-TTL seri çıktısı bozulduğunda, benchmark sonuçlarını 4 KB `metrics` bölümüne de yazar. Çıkarım tamamlandıktan sonra kartı GPIO0→GND ile tekrar yükleme moduna alıp bölümü okuyun:

```bash
python -m esptool --chip esp32 --port /dev/ttyUSB0 --before no_reset --after no_reset read_flash 0x110000 0x1000 /tmp/esp32_metrics.bin
python read_metrics.py /tmp/esp32_metrics.bin
```

`stage=5` ve beş `invoke_status=0` kaydı başarılı çalıştırmayı gösterir; diğer değerler başarısızlık ya da eksik çalışmayı belirtir. Bu bölüm yalnız benchmarka aittir. Ölçümler alınmadan gerçek gecikme veya RAM tüketimi raporlanmaz.

Kontrollü örnek karşılaştırması için `main/local_test_inputs.bin` dosyasına sırayla 3 boş sahne, 5 el ve 4 insan karesinin 96×96 gri, `piksel - 128` INT8 girdileri yazılabilir. Dosya Git tarafından yok sayılır ve yalnız yerel deney imajına gömülür. CMake dosyanın varlığını derleme sırasında algılar; kaldırınca normal sentetik benchmark derlenir. Ek sonuçlar aynı `metrics` bölümünün 128. baytından okunur. Bu deneyde gerçek kamera JPEG'leri yerel olarak alındı; kişi örnekleri yüz bölgesi çıkarılarak hazırlandı. Model skoru kalibre edilmiş olasılık veya insan sayımı doğruluğu değildir. Bu imaj kamera veya Wi-Fi çalıştırmaz.

Ana firmware'e dönüş için kartı yükleme moduna alıp:

```bash
arduino-cli upload -p /dev/ttyUSB0 --fqbn esp32:esp32:esp32cam ../esp32_cam
```

Ardından GPIO0–GND köprüsünü söküp normal açılış yapın. İki imaj arasında geçerken güç ve seri port tekrar kontrol edilmelidir.
