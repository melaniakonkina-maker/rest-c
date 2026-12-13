# Описание проекта

Проект является курсовой работой, создан на базе проекта https://github.com/mal-corp/rest-c, который расширяет его функционал, за счет добавления индивидуального модуля

Задача, которую требуется реализовать описана в файле: `.\data\task.md`

Модуль расширяющий функционал находится по пути: `.\src\modules\individual\`, файлы: `variant_mine.hpp`, `task.hpp`

Алгоритм реализует функционал калькулятор дивидендной политики компании

Установка и запуск проекта:

```powershell
git clone https://github.com/melaniakonkina-maker/rest-c
cd rest-c
mkdir build && cd build
cmake ..
cmake --build . --config Release
```

Запуск: `./build/Release/rest_server.exe`

Успешный запуск:

```
=============================================
  Server running on http://localhost:8080
  Healthcheck: http://localhost:8080/health
=============================================
```