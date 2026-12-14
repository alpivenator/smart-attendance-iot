# Yüz Tanımalı Ders Yoklama Sistemi

ESP32-CAM, Raspberry Pi Zero 2 W, Python ve SQLite kullanılarak geliştirilen yüz tanımalı ders yoklama sistemi.

## Proje Özeti

Güncel birinci aşamada ESP32-CAM görüntü yakalama ve MJPEG yayınının yanında, 80×60 gri görüntüde arka plan farkı, blob takibi ve çift sınırla özerk giriş/çıkış adayı üretir. Sayım ve cihaz ölçümleri HTTP API ile sunulur. Bu klasik yöntem insan veya öğrenci kimliğini doğrulamaz. İleride Raspberry Pi Zero 2 W olay birleştirme, doğrulama, yerel saklama ve uygunluğu ölçülmüş hafif işlemler için kullanılacaktır; ağır AI iş yükleri kapasite ölçümüne göre geçici olarak bilgisayarda çalışabilir. Web uygulaması ayrı geliştirilir. Pi için microSD henüz yoktur.

## Klasör Yapısı

```text
smart-attendance-iot/
├── docs/                   # Proje açıklaması, ön kılavuz ve sistem diyagramları
├── firmware/
│   └── esp32_cam/          # ESP32-CAM Arduino firmware ve kurulum notları
├── src/
│   ├── camera/             # Kamera kaynakları (webcam, video, ESP32-CAM)
│   ├── counting/           # Hafif giriş/çıkış sayımı
│   ├── edge/               # Olay kuyruğu ve cihaz simülatörü
│   ├── recognition/        # Yüz tespiti, vektör çıkarma ve eşleştirme
│   ├── db/                 # SQLite veritabanı şeması ve sorguları
│   └── web/                # Öğretim elemanı web paneli ve HTTP API
├── tests/                  # Birim ve entegrasyon testleri
├── scripts/                # SQLite yedekleme aracı
├── .agent/                 # Proje süreklilik belgeleri
├── .gitignore
├── AGENTS.md
├── README.md
├── requirements-edge.txt  # Pi için arayüzsüz OpenCV
├── requirements-dev.txt   # Geliştirme bilgisayarı için görüntü penceresi
├── requirements-server.txt
└── requirements.txt       # Yerel geliştirme kısayolu
```

## Dokümanlar

- [Proje Açıklaması](docs/proje_açıklaması.md)
- [Ön Kılavuz (PDF)](docs/yuz_tanima_yoklama_on_kilavuzu.pdf)
- [Sistem Diyagramı](docs/diagrams/yoklama-sistem-diyagrami-duzeltilmis.son.png)
- [Yerel yazılım geliştirme ve API](docs/local-development.md)
- [Canlıya alma hazırlığı](docs/deployment.md)
- [ESP32-CAM API ve tanı arayüzü](docs/esp32-api.md)
- [ESP32 TinyML araştırması ve benchmark](docs/esp32-tinyml.md)

## İki Kişilik Git Çalışma Akışı

Çakışmaları önlemek için aşağıdaki kurallara uyulur:

1. `main` dalına doğrudan commit/push yapılmaz; yalnızca test edilmiş ve kararlı sürümler tutulur.
2. `dev` dalı ana geliştirme/entegrasyon dalıdır. Her yeni özellik veya hata düzeltmesi `dev` dalından açılan ayrı bir dalda geliştirilir (ör. `feat/database-web-panel`, `feat/face-recognition-core`, `fix/...`).
3. Geliştirme tamamlandığında değişiklikler GitHub üzerinden **Pull Request (PR)** ile `dev` dalına birleştirilir (diğer ekip üyesinin incelemesi isteğe bağlıdır; kritik değişikliklerde önerilir).
4. `dev` dalındaki özellikler birlikte test edilip kararlı hale geldikten sonra `dev` → `main` PR'ı ile `main` dalına aktarılır.
5. Öğrenci fotoğrafları, yüz vektörleri (`data/`), SQLite veritabanı dosyaları (`*.db`, `*.sqlite3`) ve Wi-Fi/API bilgilerini içeren `.env` dosyaları kesinlikle depoya eklenmez.

## Yerel Kurulum

```bash
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements-dev.txt
```

Pi üzerinde arayüzsüz kullanım için `requirements-edge.txt`, merkezi sunucu için `requirements-server.txt` ayrıdır. Firmware kurulumu ve yükleme adımları için [ESP32-CAM notlarına](firmware/esp32_cam/README.md) bakın. Sunucu ve simülatör komutları [yerel geliştirme kılavuzunda](docs/local-development.md) yer alır.

Şu anki firmware çalışma hedefi ESP32'de otonom klasik görüntü işlemedir. Önceki bilgisayar/Pi sayım ve Flask prototipleri korunur ancak ESP32 Phase 1 tanı gösteriminde işleme veya sayım yapmaz. Doğrulanmış öğrenci yoklaması sonraki aşamadır.

Phase 1.1'de insan doğrulaması için ayrı TinyML benchmarkı derlendi; model henüz çalışan kamera firmware'ine bağlanmadı. Canlı `entries`/`exits` alanları hareketli **nesne** geçişidir; el de sayılabilir ve doğrulanmış kişi doluluğu olarak kullanılmamalıdır.

Kamera okuma denemesi: `.venv/bin/python -m src.camera http://<cihaz-ip>:81/stream --frames 10`. İlk argüman olarak `0` (webcam) veya video dosyası yolu da verilebilir.

Bilgisayarda canlı sayım: `.venv/bin/python -m src.counting 0 --show --frames 300 --roi 0.2 0.1 0.8 0.9 --line 0.5 --entry-direction down`. Çıkmak için `q` tuşuna basın. Penceresiz testte `--show` yerine `--debug-video kayit.avi` kullanılabilir. `--width`, `--height`, `--fps` kamera yakalama isteğini; `--processing-width` işleme çözünürlüğünü belirler. Video dosyası veya MJPEG URL'si aynı ilk argümanla seçilir. ROI ve çizgi, kameranın kapı görünümüne göre ayarlanmalıdır. Geçici `track_id` öğrenci kimliği değildir. MOG2 örtüşen kişileri veya kapı hareketini güvenilir biçimde ayıramaz; gerçek sayım doğruluğu etiketli geçiş videosuyla ölçülmelidir.
