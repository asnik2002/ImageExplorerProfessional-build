OCR fixture images are pre-rendered grayscale PNGs used only by tests and the packaged EXE smoke check.

- `ocr_en.png`: “IMAGE EXPLORER 12345”
- `ocr_ru.png`: “ПРИВЕТ МИР 67890”

The images are generated test data. They are loaded as files so headless CI does not depend on installed system fonts or Qt font discovery.
