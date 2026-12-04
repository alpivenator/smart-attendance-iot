# Yüz Tanımalı Ders Yoklama Sistemi

ESP32-CAM, Raspberry Pi Zero 2 W, Python ve SQLite kullanılarak geliştirilen yüz tanımalı ders yoklama sistemi.

## Proje Özeti

Sistem, sınıftaki ESP32-CAM modülünden alınan görüntüler üzerinden önceden kayıtlı öğrencileri tanır ve ders katılım bilgilerini tarih-saat bilgisiyle SQLite veritabanına kaydeder. Öğretim elemanları hazırlanan web arayüzü üzerinden güncel ve geçmiş yoklamaları inceleyebilir.

## Klasör Yapısı

```text
yoklama-projesi/
├── docs/                   # Proje açıklaması, ön kılavuz ve sistem diyagramları
├── firmware/
│   └── esp32_cam/          # ESP32-CAM Arduino C++ yapılandırması ve notları
├── src/
│   ├── camera/             # Kamera kaynakları (webcam, test klasörü, ESP32-CAM)
│   ├── recognition/        # Yüz tespiti, vektör çıkarma ve eşleştirme
│   ├── db/                 # SQLite veritabanı şeması ve sorguları
│   └── web/                # Öğretim elemanı web paneli ve HTTP API
├── tests/                  # Birim ve entegrasyon testleri
├── .gitignore
├── AGENTS.md
├── README.md
└── requirements.txt
```

## Dokümanlar

- [Proje Açıklaması](docs/proje_açıklaması.md)
- [Ön Kılavuz (PDF)](docs/yuz_tanima_yoklama_on_kilavuzu.pdf)
- [Sistem Diyagramı](docs/diagrams/yoklama-sistem-diyagrami-duzeltilmis.son.png)

## İki Kişilik Git Çalışma Akışı

Çakışmaları önlemek için aşağıdaki kurallara uyulur:

1. `main` dalına doğrudan commit/push yapılmaz; yalnızca test edilmiş ve kararlı sürümler tutulur.
2. `dev` dalı ana geliştirme/entegrasyon dalıdır. Her yeni özellik veya hata düzeltmesi `dev` dalından açılan ayrı bir dalda geliştirilir (ör. `feat/database-web-panel`, `feat/face-recognition-core`, `fix/...`).
3. Geliştirme tamamlandığında değişiklikler GitHub üzerinden **Pull Request (PR)** ile `dev` dalına birleştirilir (diğer ekip üyesinin incelemesi isteğe bağlıdır; kritik değişikliklerde önerilir).
4. `dev` dalındaki özellikler birlikte test edilip kararlı hale geldikten sonra `dev` → `main` PR'ı ile `main` dalına aktarılır.
5. Öğrenci fotoğrafları, yüz vektörleri (`data/`), SQLite veritabanı dosyaları (`*.db`, `*.sqlite3`) ve Wi-Fi/API bilgilerini içeren `.env` dosyaları kesinlikle depoya eklenmez.

## Yerel Kurulum (Şablon)

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
```
