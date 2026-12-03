# Пример сценария

Файл [basic.csv](basic.csv) задаёт три поездки. Запуск из корня проекта после сборки Release:

```sh
./build/release/elevator_simulator --scenario examples/basic.csv --output results/basic
```

По завершении в `results/basic` появятся `events.csv`, `requests.csv` и `report.csv`.
