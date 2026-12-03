-- Case Files for Paperio: complete game, data, UI and Russian text live on SD.
-- MIT License
-- 
-- Copyright (c) 2026 Omer Faruk Inel
-- 
-- Permission is hereby granted, free of charge, to any person obtaining a copy
-- of this software and associated documentation files (the "Software"), to deal
-- in the Software without restriction, including without limitation the rights
-- to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
-- copies of the Software, and to permit persons to whom the Software is
-- furnished to do so, subject to the following conditions:
-- 
-- The above copyright notice and this permission notice shall be included in all
-- copies or substantial portions of the Software.
-- 
-- THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
-- IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
-- FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
-- AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
-- LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
-- OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
-- SOFTWARE.
local CaseText={["TITLE"]="Дело №",["CLUES"]="Улики",["TABLES"]="Таблица",["UNDO"]="Отменить ход",["CHECK"]="Проверить",["HINT"]="Подсказка",["NEXT"]="Следующее дело",["PREVIOUS"]="Предыдущее дело",["LEVEL"]="Сложность",["RESTART"]="Начать заново",["RULES"]="Как играть",["MENU"]="Меню",["EASY"]="Легко",["MEDIUM"]="Средне",["HARD"]="Сложно",["MARK"]="Отметить",["PREV"]="Пред.",["NEXT_SHORT"]="След.",["SOLVED"]="Дело закрыто! Выберите следующее дело в меню.",["SAVE_ERROR"]="Не удалось сохранить игру. Проверьте SD-карту.",["CHECK_OK"]="Ошибок в отметках нет.",["CHECK_BAD"]="Неверных отметок: %d",["HINT_MSG"]="Подсказка изменила отметку.",["HINT_LOCKED"]="Эта галочка поставлена подсказкой.",["CONFLICT"]="В строке или столбце несколько галочек.",["RESET_QUESTION"]="Стереть отметки текущего дела?",["STRIKE"]="Зачерк.",["RESTORE"]="Вернуть",["NAME"]="Имя",["TRUE"]="соответствуют одному человеку.",["FALSE"]="относятся к разным людям.",["XOR"]="соответствует ровно одному из вариантов:",["OR"]="либо",["PAIR"]="Один из пары",["PAIR_OTHER"]="соответствует",["PAIR_END"]="а другой —",["LESS"]="раньше идёт",["THAN"]="по сравнению с",["DIFFERENCE"]="позже на %d позиций идёт",["CATEGORY"]="В исходном порядке категории",["GOAL"]="Выясните, какие сведения относятся к каждому человеку. Читайте улики и ставьте галочки в таблицах с именами.",["RULES_TEXT"]="Общий экран содержит улики, вкладки и таблицу. Удерживайте «Выбор» около секунды, чтобы переключать активную область: улики → вкладки → таблица. В таблице направления двигают курсор, короткий «Выбор» меняет отметку. В уликах Вверх/Вниз выбирают улику, Влево/Вправо листают страницы, короткий «Выбор» зачёркивает её. Удерживайте Вправо в области улик, чтобы открыть все улики по порядку. В окне Вверх/Вниз прокручивают текст, Влево/Вправо листают страницы, Выбор открывает следующую страницу. Назад закрывает окно. На вкладках направления выбирают карточку, и поле сразу показывает соответствующую таблицу. «Выбор» переводит курсор на поле. Назад на общем экране открывает меню. В каждом деле есть несколько людей. У каждого — свой вариант в каждой категории: например, свой этаж и время приезда. Прочитайте улики в меню и определите все соответствия. Кнопки направлений перемещают курсор, Выбор меняет отметку: пусто → крестик → галочка → пусто. Галочка означает «да, подходит», крестик — «нет, не подходит». Точки рядом с галочкой лишь показывают исключённые варианты. Переключайте таблицы через меню. Использованную улику можно зачеркнуть; повторное нажатие вернёт её. Условие «ровно одно из двух» означает, что верна только одна из двух фраз, а вторая неверна. В парной улике речь о двух разных людях: один подходит к первому описанию, другой — ко второму, но пока неизвестно кто. Подсказка сначала убирает ошибочную отметку, а затем ставит правильную галочку. Проверка сообщает число ошибок. Дело решено, когда в таблицах с именами у каждого человека найдены все верные варианты. Сравнения по времени учитывают ночь: в музее 00:00 идёт после 23:00. Разница в часах, этажах, днях и местах считается по всей шкале, даже если промежуточного значения нет в этом деле.",["CLUE_COUNT"]="Улика %d/%d",["PROGRESS"]="Закрыто: %d/200",["NAT_UNUSED"]="",["NAT_NAME_PRED"]="— это %s",["NAT_NAME_NEG"]="— это не %s",["NAT_XOR"]="Верно ровно одно из двух: %s; либо %s.",["NAT_PAIR"]="Есть два разных человека: %s и %s. Один %s, а другой %s.",["BOARD_GOAL"]="Найдите для каждого: ",["BOARD_CLUES"]="Улики %d/%d",["BOARD_TABLES"]="Таблица %d/%d",["BOARD_HOLD"]="Удерж. Выбор: область · →: улика",["BOARD_FIELD"]="Поле",["NUMBER_TITLE"]="Дело №%d",["HOLD_CONFIRM"]="Удерж. Выбор: сменить область",["HOLD_ALL_CLUES"]="Удерж. →: улики",["POPUP_SCROLL"]="↑/↓: строка · ←/→: страница",["VICTORY_MESSAGE"]="Дело успешно раскрыто! Все соответствия найдены.",["VICTORY_MENU"]="Вернуться в меню",["BACK"]="Назад",["SELECT"]="Выбор",["UP"]="Вверх",["DOWN"]="Вниз",["LEFT"]="Влево",["RIGHT"]="Вправо",["CONTINUE"]="Продолжить",["EXIT"]="Вернуться в каталог",["YES"]="Да"}
local CaseThemes={{["title"]="Отель у моря",["story"]="Гости отеля потеряли вещи. Восстановите сведения о каждом.",["names"]={"Ада","Бруно","Клара","Дениз","Элиф","Фарид"},["categories"]={"Этаж","Приезд","Потерянная вещь"},["items"]={{"1","2","3","4","5","6"},{"18:00","19:00","20:00","21:00","22:00","23:00"},{"шарф","часы","кольцо","перчатка","ключ","шляпа"}},["natural"]={{["items"]={{"Гость с 1-го этажа","живёт на 1-м этаже","живёт не на 1-м этаже"},{"Гость с 2-го этажа","живёт на 2-м этаже","живёт не на 2-м этаже"},{"Гость с 3-го этажа","живёт на 3-м этаже","живёт не на 3-м этаже"},{"Гость с 4-го этажа","живёт на 4-м этаже","живёт не на 4-м этаже"},{"Гость с 5-го этажа","живёт на 5-м этаже","живёт не на 5-м этаже"},{"Гость с 6-го этажа","живёт на 6-м этаже","живёт не на 6-м этаже"}},["less"]="живёт ниже, чем",["after"]="живёт на %s выше, чем",["units"]={"этаж","этажа","этажей"}},{["items"]={{"Гость, приехавший в 18:00,","приезжает в 18:00","приезжает не в 18:00"},{"Гость, приехавший в 19:00,","приезжает в 19:00","приезжает не в 19:00"},{"Гость, приехавший в 20:00,","приезжает в 20:00","приезжает не в 20:00"},{"Гость, приехавший в 21:00,","приезжает в 21:00","приезжает не в 21:00"},{"Гость, приехавший в 22:00,","приезжает в 22:00","приезжает не в 22:00"},{"Гость, приехавший в 23:00,","приезжает в 23:00","приезжает не в 23:00"}},["less"]="приезжает раньше, чем",["after"]="приезжает на %s позже, чем",["units"]={"час","часа","часов"}},{["items"]={{"Гость, потерявший шарф,","теряет шарф","не теряет шарф"},{"Гость, потерявший часы,","теряет часы","не теряет часы"},{"Гость, потерявший кольцо,","теряет кольцо","не теряет кольцо"},{"Гость, потерявший перчатку,","теряет перчатку","не теряет перчатку"},{"Гость, потерявший ключ,","теряет ключ","не теряет ключ"},{"Гость, потерявший шляпу,","теряет шляпу","не теряет шляпу"}},["less"]="",["after"]="",["units"]={"","",""}}}},{["title"]="Ночной поезд",["story"]="Проводник потерял список пассажиров. Помогите его восстановить.",["names"]={"Антон","Беа","Джем","Дора","Эмиль","Фэй"},["categories"]={"Вагон","Город","Напиток"},["items"]={{"1","2","3","4","5","6"},{"Грац","София","Сплит","Брно","Лион","Турин"},{"чай","газировка","какао","сок","вода","молоко"}},["natural"]={{["items"]={{"Пассажир из вагона №1","едет в вагоне №1","едет не в вагоне №1"},{"Пассажир из вагона №2","едет в вагоне №2","едет не в вагоне №2"},{"Пассажир из вагона №3","едет в вагоне №3","едет не в вагоне №3"},{"Пассажир из вагона №4","едет в вагоне №4","едет не в вагоне №4"},{"Пассажир из вагона №5","едет в вагоне №5","едет не в вагоне №5"},{"Пассажир из вагона №6","едет в вагоне №6","едет не в вагоне №6"}},["less"]="едет ближе к началу поезда, чем",["after"]="едет на %s ближе к хвосту поезда, чем",["units"]={"вагон","вагона","вагонов"}},{["items"]={{"Пассажир, направляющийся в Грац,","едет в Грац","едет не в Грац"},{"Пассажир, направляющийся в Софию,","едет в Софию","едет не в Софию"},{"Пассажир, направляющийся в Сплит,","едет в Сплит","едет не в Сплит"},{"Пассажир, направляющийся в Брно,","едет в Брно","едет не в Брно"},{"Пассажир, направляющийся в Лион,","едет в Лион","едет не в Лион"},{"Пассажир, направляющийся в Турин,","едет в Турин","едет не в Турин"}},["less"]="",["after"]="",["units"]={"","",""}},{["items"]={{"Пассажир, заказавший чай,","заказывает чай","не заказывает чай"},{"Пассажир, заказавший газировку,","заказывает газировку","не заказывает газировку"},{"Пассажир, заказавший какао,","заказывает какао","не заказывает какао"},{"Пассажир, заказавший сок,","заказывает сок","не заказывает сок"},{"Пассажир, заказавший воду,","заказывает воду","не заказывает воду"},{"Пассажир, заказавший молоко,","заказывает молоко","не заказывает молоко"}},["less"]="",["after"]="",["units"]={"","",""}}}},{["title"]="Конкурс выпечки",["story"]="Судьи перепутали записи о пекарях. Разберитесь в результатах.",["names"]={"Альба","Бен","Кора","Дилек","Эзра","Флора"},["categories"]={"Место","Пирог","Деревня"},["items"]={{"1","2","3","4","5","6"},{"лимон","слива","инжир","яблоко","груша","мёд"},{"Эшби","Брук","Элмби","Фенли","Окстон","Уик"}},["natural"]={{["items"]={{"Участник, занявший 1-е место,","занимает 1-е место","занимает не 1-е место"},{"Участник, занявший 2-е место,","занимает 2-е место","занимает не 2-е место"},{"Участник, занявший 3-е место,","занимает 3-е место","занимает не 3-е место"},{"Участник, занявший 4-е место,","занимает 4-е место","занимает не 4-е место"},{"Участник, занявший 5-е место,","занимает 5-е место","занимает не 5-е место"},{"Участник, занявший 6-е место,","занимает 6-е место","занимает не 6-е место"}},["less"]="занимает более высокое место, чем",["after"]="занимает место на %s ниже, чем",["units"]={"место","места","мест"}},{["items"]={{"Участник, испёкший лимонный пирог,","печёт лимонный пирог","печёт не лимонный пирог"},{"Участник, испёкший сливовый пирог,","печёт сливовый пирог","печёт не сливовый пирог"},{"Участник, испёкший инжирный пирог,","печёт инжирный пирог","печёт не инжирный пирог"},{"Участник, испёкший яблочный пирог,","печёт яблочный пирог","печёт не яблочный пирог"},{"Участник, испёкший грушевый пирог,","печёт грушевый пирог","печёт не грушевый пирог"},{"Участник, испёкший медовый пирог,","печёт медовый пирог","печёт не медовый пирог"}},["less"]="",["after"]="",["units"]={"","",""}},{["items"]={{"Участник из деревни Эшби","живёт в деревне Эшби","живёт не в деревне Эшби"},{"Участник из деревни Брук","живёт в деревне Брук","живёт не в деревне Брук"},{"Участник из деревни Элмби","живёт в деревне Элмби","живёт не в деревне Элмби"},{"Участник из деревни Фенли","живёт в деревне Фенли","живёт не в деревне Фенли"},{"Участник из деревни Окстон","живёт в деревне Окстон","живёт не в деревне Окстон"},{"Участник из деревни Уик","живёт в деревне Уик","живёт не в деревне Уик"}},["less"]="",["after"]="",["units"]={"","",""}}}},{["title"]="Старая библиотека",["story"]="Библиотекарь восстанавливает посещения за прошлую неделю.",["names"]={"Арда","Белла","Джан","Дана","Ева","Финн"},["categories"]={"День","Взятая книга","Стол"},["items"]={{"Пн","Вт","Ср","Чт","Пт","Сб"},{"атлас","дневник","стихи","роман","пьеса","сказки"},{"1","2","3","4","5","6"}},["natural"]={{["items"]={{"Читатель, пришедший в понедельник,","приходит в понедельник","приходит не в понедельник"},{"Читатель, пришедший во вторник,","приходит во вторник","приходит не во вторник"},{"Читатель, пришедший в среду,","приходит в среду","приходит не в среду"},{"Читатель, пришедший в четверг,","приходит в четверг","приходит не в четверг"},{"Читатель, пришедший в пятницу,","приходит в пятницу","приходит не в пятницу"},{"Читатель, пришедший в субботу,","приходит в субботу","приходит не в субботу"}},["less"]="приходит раньше на неделе, чем",["after"]="приходит на %s позже, чем",["units"]={"день","дня","дней"}},{["items"]={{"Читатель, взявший атлас,","берёт атлас","не берёт атлас"},{"Читатель, взявший дневник,","берёт дневник","не берёт дневник"},{"Читатель, взявший сборник стихов,","берёт сборник стихов","не берёт сборник стихов"},{"Читатель, взявший роман,","берёт роман","не берёт роман"},{"Читатель, взявший пьесу,","берёт пьесу","не берёт пьесу"},{"Читатель, взявший сборник сказок,","берёт сборник сказок","не берёт сборник сказок"}},["less"]="",["after"]="",["units"]={"","",""}},{["items"]={{"Читатель за столом №1","сидит за столом №1","сидит не за столом №1"},{"Читатель за столом №2","сидит за столом №2","сидит не за столом №2"},{"Читатель за столом №3","сидит за столом №3","сидит не за столом №3"},{"Читатель за столом №4","сидит за столом №4","сидит не за столом №4"},{"Читатель за столом №5","сидит за столом №5","сидит не за столом №5"},{"Читатель за столом №6","сидит за столом №6","сидит не за столом №6"}},["less"]="сидит ближе к двери, чем",["after"]="сидит на %s дальше от двери, чем",["units"]={"стол","стола","столов"}}}},{["title"]="Утро в гавани",["story"]="Начальник гавани записывает утренний улов моряков.",["names"]={"Арас","Бо","Клео","Дуру","Эсме","Фен"},["categories"]={"Лодка","Улов","Возврат"},["items"]={{"Чайка","Стриж","Жемчуг","Выдра","Комета","Крапивник"},{"треска","краб","кальмар","угорь","хек","тунец"},{"05:00","06:00","07:00","08:00","09:00","10:00"}},["natural"]={{["items"]={{"Моряк с лодки «Чайка»","плывёт на лодке «Чайка»","плывёт не на лодке «Чайка»"},{"Моряк с лодки «Стриж»","плывёт на лодке «Стриж»","плывёт не на лодке «Стриж»"},{"Моряк с лодки «Жемчуг»","плывёт на лодке «Жемчуг»","плывёт не на лодке «Жемчуг»"},{"Моряк с лодки «Выдра»","плывёт на лодке «Выдра»","плывёт не на лодке «Выдра»"},{"Моряк с лодки «Комета»","плывёт на лодке «Комета»","плывёт не на лодке «Комета»"},{"Моряк с лодки «Крапивник»","плывёт на лодке «Крапивник»","плывёт не на лодке «Крапивник»"}},["less"]="",["after"]="",["units"]={"","",""}},{["items"]={{"Моряк, поймавший треску,","ловит треску","не ловит треску"},{"Моряк, поймавший краба,","ловит краба","не ловит краба"},{"Моряк, поймавший кальмара,","ловит кальмара","не ловит кальмара"},{"Моряк, поймавший угря,","ловит угря","не ловит угря"},{"Моряк, поймавший хека,","ловит хека","не ловит хека"},{"Моряк, поймавший тунца,","ловит тунца","не ловит тунца"}},["less"]="",["after"]="",["units"]={"","",""}},{["items"]={{"Моряк, вернувшийся в 05:00,","возвращается в 05:00","возвращается не в 05:00"},{"Моряк, вернувшийся в 06:00,","возвращается в 06:00","возвращается не в 06:00"},{"Моряк, вернувшийся в 07:00,","возвращается в 07:00","возвращается не в 07:00"},{"Моряк, вернувшийся в 08:00,","возвращается в 08:00","возвращается не в 08:00"},{"Моряк, вернувшийся в 09:00,","возвращается в 09:00","возвращается не в 09:00"},{"Моряк, вернувшийся в 10:00,","возвращается в 10:00","возвращается не в 10:00"}},["less"]="возвращается раньше, чем",["after"]="возвращается на %s позже, чем",["units"]={"час","часа","часов"}}}},{["title"]="Ночь в музее",["story"]="В музее что-то произошло. Сопоставьте запутанные отчёты охраны.",["names"]={"Асли","Борис","Джерен","Дарио","Эда","Феликс"},["categories"]={"Зал","Обход","Что заметил"},["items"]={{"Египет","Рим","Нубия","Китай","Майя","Инки"},{"21:00","22:00","23:00","00:00","01:00","02:00"},{"шум","свет","сквозняк","шаги","эхо","запах"}},["natural"]={{["items"]={{"Смотритель зала Древнего Египта","охраняет зал Древнего Египта","охраняет не зал Древнего Египта"},{"Смотритель зала Древнего Рима","охраняет зал Древнего Рима","охраняет не зал Древнего Рима"},{"Смотритель зала Нубии","охраняет зал Нубии","охраняет не зал Нубии"},{"Смотритель зала Китая","охраняет зал Китая","охраняет не зал Китая"},{"Смотритель зала Майя","охраняет зал Майя","охраняет не зал Майя"},{"Смотритель зала Инков","охраняет зал Инков","охраняет не зал Инков"}},["less"]="",["after"]="",["units"]={"","",""}},{["items"]={{"Смотритель, вышедший на обход в 21:00,","выходит на обход в 21:00","выходит на обход не в 21:00"},{"Смотритель, вышедший на обход в 22:00,","выходит на обход в 22:00","выходит на обход не в 22:00"},{"Смотритель, вышедший на обход в 23:00,","выходит на обход в 23:00","выходит на обход не в 23:00"},{"Смотритель, вышедший на обход в 00:00,","выходит на обход в 00:00","выходит на обход не в 00:00"},{"Смотритель, вышедший на обход в 01:00,","выходит на обход в 01:00","выходит на обход не в 01:00"},{"Смотритель, вышедший на обход в 02:00,","выходит на обход в 02:00","выходит на обход не в 02:00"}},["less"]="выходит на обход раньше, чем",["after"]="выходит на обход на %s позже, чем",["units"]={"час","часа","часов"}},{["items"]={{"Смотритель, заметивший шум,","замечает шум","не замечает шум"},{"Смотритель, заметивший свет,","замечает свет","не замечает свет"},{"Смотритель, заметивший сквозняк,","замечает сквозняк","не замечает сквозняк"},{"Смотритель, заметивший шаги,","замечает шаги","не замечает шаги"},{"Смотритель, заметивший эхо,","замечает эхо","не замечает эхо"},{"Смотритель, заметивший запах,","замечает запах","не замечает запах"}},["less"]="",["after"]="",["units"]={"","",""}}}}}
-- BEGIN CASEFILES BANK (generated; all 600 original puzzles)
local bank64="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"
local lengths64="REVPQT5EPj46Q0Y5N0lEPz9CPEFOQ0g6PDxCRDk8RjFFPEM5Qz9FQUVEOjw+TEA5PENBP0E/SDxFPzw8QUFBOT5EOD5EQTk8QUBDQ0BBPERBO0hESEU9Rjo7QkNHP0k9QDlLREA5OEFLPkA7NjpCOEpCRkFGOjo8RDo3SDxGQUE6SUI/PkhBRUc6QUFAPjxCPUA0OUM/P0A8UjxBPUw3PztCPj5BQj01O0FLRj9KQThCQUI+PEI6QUVCOTZERUBFP1BDOzxJQz5fYWBWWmFWVV9lVlRqZWNiV1ZmV1JSUldcXmBPW1ZgWVlaXldgX1lhWmVSV1dUV2FjUmFdWVViVlVSV2JSVlxpXWFiU1NZVltpYFhVXllZUFRUWGNYUlFgXWJVXFlTUlxVYGBWVFZXYFRTUVhcV1RSXVhNXV9eV2daVFZQXWRJVVhmYF5YWFhbZV5YYVtUXVFeWWZVTVNVUldgVllbW15XYV9fXFxYVWdeWGJcYVJVTGVdYGBVWl5VVVJgWWRbYFhaVVZXaWBjTHB0b298b3Zeenp7eX1ndYJ9c2pxcnhqeH53eINsam9xb3BxdXd5an9yfHJzcGx3cnR0cXh2dHx6eHhyeHNzcnd0bH95eHVtemh1d25pdXltdnNvenFqdIF5f21ueH2DfHOFYntsg3Vyc392g4J1gHNzcXZ1enNzdHl4cnl3iXlzaHZsdXhye2p3fGN1dHB2eH1wc29ranV3cW94dHpueHZ2cX93cHN7eHB2eXFucXt3aXtzcnVteHl8hoJud31xbG93a3Z4ZW5z"
local alphabet="012345:!=eo<+,"
local base64="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local inverse={}
for i=1,#base64 do inverse[base64:byte(i)]=i-1 end
local function bankByte(text,n)
 local at=(n//3)*4+1;local part=n%3
 local a,b,c,d=inverse[text:byte(at)]or 0,inverse[text:byte(at+1)]or 0,inverse[text:byte(at+2)]or 0,inverse[text:byte(at+3)]or 0
 if part==0 then return (a<<2)|(b>>4) elseif part==1 then return ((b&15)<<4)|(c>>2) else return ((c&3)<<6)|d end
end
local bankOffsets={0}
for i=1,600 do bankOffsets[i+1]=bankOffsets[i]+bankByte(lengths64,i-1) end
local function casefilesBankLine(level,index)
 if type(level)~='number' or type(index)~='number' or level%1~=0 or index%1~=0 or level<0 or level>2 or index<0 or index>=200 then return nil end
 local n=level*200+index+1;local result={};local previous=-1;local value=0
 for p=bankOffsets[n],bankOffsets[n+1]-1 do
  local byte=p//2;if byte~=previous then value=bankByte(bank64,byte);previous=byte end
  local digit=p%2==0 and value>>4 or value&15
  result[#result+1]=alphabet:sub(digit+1,digit+1)
 end
 return table.concat(result)
end
-- END CASEFILES BANK
-- Case Files rules and byte-compatible CAS1 saves. All indices in model fields
-- follow native zero-based coordinates; Lua array storage itself is one-based.
local M={Blank=0,Cross=1,Tick=2,Hint=3}
M.bankLine=casefilesBankLine
local G={}
local function tick(mark)return mark==2 or mark==3 end
local function digit(c)
 local n=c:byte();if not n then return -1 end
 if n>=48 and n<=57 then return n-48 elseif n>=97 and n<=122 then return n-87 end;return -1
end
local function zeros(n)local a={}for i=1,n do a[i]=0 end;return a end
function M.parse(line)
 if type(line)~='string' or #line<10 or #line>512 then return nil end
 local colon=line:find(':',1,true);if not colon then return nil end
 local theme,k,n=digit(line:sub(1,1)),digit(line:sub(2,2)),digit(line:sub(3,3))
 if theme<0 or theme>=6 or k<3 or k>4 or n<4 or n>5 then return nil end
 local p={theme=theme,k=k,n=n,groups={},clues={}};local at=4
 for g=0,k-1 do
  if at>=colon then return nil end
  local kind=digit(line:sub(at,at));at=at+1
  if kind<0 or kind>3 or (g==0)~=(kind==0) then return nil end
  local group={kind=kind,items={},owner={},slot={}};local seen={}
  for s=0,n-1 do
   if at>=colon then return nil end
   local item=digit(line:sub(at,at));at=at+1
   if item<0 or item>=6 or seen[item] then return nil end
   seen[item]=true;group.items[s+1]=item
  end
  seen={}
  for person=0,n-1 do
   local slot=person
   if g>0 then if at>=colon then return nil end;slot=digit(line:sub(at,at));at=at+1 end
   if slot<0 or slot>=n or seen[slot] then return nil end
   seen[slot]=true;group.slot[person+1]=slot;group.owner[slot+1]=person
  end
  p.groups[g+1]=group
 end
 if at~=colon then return nil end;at=colon+1
 while at<=#line and line:sub(at,at)~='.' do
  local t=line:sub(at,at);at=at+1
  if t~='=' and t~='!' and t~='e' and t~='o' and t~='<' and t~='+' then return nil end
  local clue={type=t,count=t=='e' and 3 or t=='o' and 4 or 2,group=0,difference=0,entities={}}
  for i=1,clue.count do
   if at+1>#line then return nil end
   local g,s=digit(line:sub(at,at)),digit(line:sub(at+1,at+1));at=at+2
   if g<0 or g>=k or s<0 or s>=n then return nil end
   clue.entities[i]={group=g,slot=s}
  end
  if t=='<' or t=='+' then
   if at>#line then return nil end;local g=digit(line:sub(at,at));at=at+1
   if g<1 or g>=k then return nil end;clue.group=g
  end
  if t=='+' then
   if at>#line then return nil end;local d=digit(line:sub(at,at));at=at+1
   if d<1 or d>5 then return nil end;clue.difference=d
  end
  p.clues[#p.clues+1]=clue;if #p.clues>12 then return nil end
  local sep=line:sub(at,at)
  if sep==',' then at=at+1 elseif at<=#line and sep~='.' then return nil end
 end
 while at<=#line do if line:sub(at,at)~='.' then return nil end;at=at+1 end
 if #p.clues==0 then return nil end;return p
end
function M.who(p,e)return p.groups[e.group+1].owner[e.slot+1] end
function M.clueTrue(p,c)
 local a,b=M.who(p,c.entities[1]),M.who(p,c.entities[2])
 if c.type=='=' then return a==b elseif c.type=='!' then return a~=b
 elseif c.type=='e' then return (a==b)~=(a==M.who(p,c.entities[3]))
 elseif c.type=='o' then local x,y=M.who(p,c.entities[3]),M.who(p,c.entities[4]);return a~=b and ((a==x and b==y)or(a==y and b==x)) end
 local g=p.groups[c.group+1];local va,vb=g.items[g.slot[a+1]+1],g.items[g.slot[b+1]+1]
 return c.type=='<' and va<vb or c.type=='+' and va-vb==c.difference
end
function M.new()
 local g={level=0,index=0,table=0,cursor=0,pairCount=0,pairs={},marks={},struck=zeros(12),completed=zeros(75),positions=zeros(3),history={}}
 for k,v in pairs(G)do g[k]=v end
 for i=1,6 do g.marks[i]=zeros(25)end
 return g
end
function G:open(level,index)
 local p=M.parse(M.bankLine(level,index));if not p then return false end
 self.level,self.index,self.puzzle=level,index,p;self.pairs={}
 for a=0,p.k-1 do for b=a+1,p.k-1 do self.pairs[#self.pairs+1]={a=a,b=b}end end
 self.pairCount=#self.pairs;self.positions[level+1]=index;self:reset(false);return true
end
function G:reset(clearCompleted)
 for pi=1,6 do self.marks[pi]=zeros(25)end
 self.struck=zeros(12);self.history={};self.cursor=0;self.table=0
 if clearCompleted~=false then local bit=self.level*200+self.index;self.completed[bit//8+1]=self.completed[bit//8+1]&~(1<<(bit%8)) end
end
function G:belongs(pi,a,b)
 local pair=self.pairs[pi+1];return self.puzzle.groups[pair.a+1].owner[a+1]==self.puzzle.groups[pair.b+1].owner[b+1]
end
function G:setMark(pi,cell,value)
 if #self.history==400 then table.remove(self.history,1)end
 self.history[#self.history+1]=pi*100+cell*4+self.marks[pi+1][cell+1];self.marks[pi+1][cell+1]=value
end
function G:cycle()
 if self:solved() or self.marks[self.table+1][self.cursor+1]==M.Hint then return false end
 self:setMark(self.table,self.cursor,(self.marks[self.table+1][self.cursor+1]+1)%3);self:noteSolved();return true
end
function G:undo()
 if #self.history==0 or self:solved()then return false end
 local change=table.remove(self.history);local pi,cell,before=change//100,(change%100)//4,change%4;self.marks[pi+1][cell+1]=before;self.table=pi;self.cursor=cell;return true
end
function G:wrongCount()
 local n,out=self.puzzle.n,0
 for pi=0,self.pairCount-1 do for c=0,n*n-1 do local m=self.marks[pi+1][c+1];if m~=0 and tick(m)~=self:belongs(pi,c//n,c%n)then out=out+1 end end end
 return out
end
function G:solved()
 local p=self.puzzle;if not p or p.n==0 then return false end
 for pi=0,self.pairCount-1 do if self.pairs[pi+1].a==0 then
  local count=0
  for c=0,p.n*p.n-1 do if tick(self.marks[pi+1][c+1])then if not self:belongs(pi,c//p.n,c%p.n)then return false end;count=count+1 end end
  if count~=p.n then return false end
 end end
 return true
end
function G:hint()
 if self:solved()then return false end
 local n=self.puzzle.n
 for pass=0,1 do for pi=0,self.pairCount-1 do if (pi==self.table)==(pass==0) then
  for c=0,n*n-1 do local mark=self.marks[pi+1][c+1];if mark~=0 and tick(mark)~=self:belongs(pi,c//n,c%n)then self:setMark(pi,c,M.Blank);self.table=pi;self.cursor=c;return true end end
 end end end
 for pass=0,1 do for pi=0,self.pairCount-1 do if (pi==self.table)==(pass==0) and (pi==self.table or self.pairs[pi+1].a==0)then
  for c=0,n*n-1 do if self:belongs(pi,c//n,c%n) and not tick(self.marks[pi+1][c+1])then self:setMark(pi,c,M.Hint);self.table=pi;self.cursor=c;self:noteSolved();return true end end
 end end end
 return false
end
function G:ruledOut(pi,a,b)
 local n=self.puzzle.n
 for j=0,n-1 do if (j~=b and tick(self.marks[pi+1][a*n+j+1]))or(j~=a and tick(self.marks[pi+1][j*n+b+1]))then return true end end
 return false
end
function G:conflict(pi,a,b)return tick(self.marks[pi+1][a*self.puzzle.n+b+1])and self:ruledOut(pi,a,b)end
function G:noteSolved()
 if self:solved()then local bit=self.level*200+self.index;self.completed[bit//8+1]=self.completed[bit//8+1]|(1<<(bit%8))end
end
function G:isCompleted(level,index)
 if level<0 or level>=3 or index<0 or index>=200 then return false end
 local bit=level*200+index;return self.completed[bit//8+1]&(1<<(bit%8))~=0
end
function G:completedCount(level)local n=0;for i=0,199 do if self:isCompleted(level,i)then n=n+1 end end;return n end
local function u32(value)return string.char(value&255,(value>>8)&255,(value>>16)&255,(value>>24)&255)end
local function get32(b,at)local a,c,d,e=b:byte(at,at+3);if not e then return nil end;return a|(c<<8)|(d<<16)|(e<<24)end
local function hash(b,n)local h=2166136261;for i=1,n do h=((h~b:byte(i))*16777619)&0xffffffff end;return h end
function G:encode()
 local out={'CAS'..string.char(1,self.level,self.index,self.table,self.cursor),string.char(table.unpack(self.positions)),string.char(table.unpack(self.completed)),string.char(table.unpack(self.struck))}
 for pi=1,6 do out[#out+1]=string.char(table.unpack(self.marks[pi]))end
 out[#out+1]=u32(#self.history)
 -- Keep serialization's temporary arrays bounded even with 400 undo entries.
 for start=1,#self.history,32 do
  local bytes={}
  for i=start,math.min(start+31,#self.history)do
   local change=self.history[i];bytes[#bytes+1]=change//100;bytes[#bytes+1]=(change%100)//4;bytes[#bytes+1]=change%4
  end
  out[#out+1]=string.char(table.unpack(bytes))
 end
 local b=table.concat(out);return b..u32(hash(b,#b))
end
function G:decode(b)
 local base=252
 if type(b)~='string' or #b<base+4 or #b>base+1200+4 or b:sub(1,4)~='CAS'..string.char(1) or get32(b,#b-3)~=hash(b,#b-4)then return false end
 local out=M.new();local level,index,tab,cursor=b:byte(5,8)
 if not out:open(level,index)or tab>=out.pairCount or cursor>=out.puzzle.n*out.puzzle.n then return false end
 out.table,out.cursor=tab,cursor;local at=9
 for i=1,3 do local v=b:byte(at);at=at+1;if v>=200 then return false end;out.positions[i]=v end
 if out.positions[out.level+1]~=out.index then return false end
 for i=1,75 do out.completed[i]=b:byte(at);at=at+1 end
 for i=1,12 do local v=b:byte(at);at=at+1;if v>1 or (i>#out.puzzle.clues and v~=0)then return false end;out.struck[i]=v end
 for pi=0,5 do for c=0,24 do
  local v=b:byte(at);at=at+1
  if v>M.Hint or (v~=0 and (pi>=out.pairCount or c>=out.puzzle.n*out.puzzle.n))then return false end
  if v==M.Hint and not out:belongs(pi,c//out.puzzle.n,c%out.puzzle.n)then return false end
  out.marks[pi+1][c+1]=v
 end end
 local count=get32(b,at);at=at+4
 if count>400 or at+count*3+3~=#b then return false end
 for i=1,count do
  local pi,cell,before=b:byte(at,at+2);at=at+3
  if pi>=out.pairCount or cell>=out.puzzle.n*out.puzzle.n or before>M.Hint then return false end
  if before==M.Hint and not out:belongs(pi,cell//out.puzzle.n,cell%out.puzzle.n)then return false end
  out.history[i]=pi*100+cell*4+before
 end
 out:noteSolved()
 for k,v in pairs(out)do self[k]=v end
 return true
end

local T=CaseText
local S={screen='playing',focus='grid',selected=0,clue=0,tabCursor=0,cluePopup=false,popupLine=0,helpLine=0,
 victoryPopup=false,victoryChoice=0,victoryAnnounced=false,message='',saveFailed=false}
local game=M.new()
local screens={playing=0,menu=1,clues=2,tables=3,levels=4,rules=5,restart=6}
local screenNames={[0]='playing','menu','clues','tables','levels','rules','restart'}
local focuses={grid=0,clues=1,tabs=2};local focusNames={[0]='grid','clues','tabs'}
local levels={T.EASY,T.MEDIUM,T.HARD}
local menu={T.CONTINUE,T.CLUES,T.TABLES,T.UNDO,T.CHECK,T.HINT,T.NEXT,T.PREVIOUS,T.LEVEL,T.RESTART,T.RULES,T.EXIT}
local Text={}
local function fill(pattern,values)
 local i=0;return (pattern:gsub('%%s',function()i=i+1;return values[i] or '' end))
end
local function theme(p)return CaseThemes[p.theme+1]end
local function natural(p,g)return theme(p).natural[p.groups[g+1].kind]end
function Text.themeTitle(p)return theme(p).title end
function Text.themeStory(p)return theme(p).story end
function Text.category(p,g)return g==0 and T.NAME or theme(p).categories[p.groups[g+1].kind]end
function Text.item(p,g,s)
 local i=p.groups[g+1].items[s+1]+1
 return g==0 and theme(p).names[i] or theme(p).items[p.groups[g+1].kind][i]
end
local function person(p,e)return natural(p,e.group).items[p.groups[e.group+1].items[e.slot+1]+1]end
local function subject(p,e)return e.group==0 and Text.item(p,e.group,e.slot) or person(p,e)[1]end
local function predicate(p,e,negative)
 if e.group==0 then return fill(negative and T.NAT_NAME_NEG or T.NAT_NAME_PRED,{Text.item(p,e.group,e.slot)})end
 return person(p,e)[negative and 3 or 2]
end
function Text.entity(p,e)
 local s=subject(p,e);if s:sub(-1)==',' then s=s:sub(1,-2)end
 if e.group~=0 then local c=utf8.codepoint(s);if c and c>=0x410 and c<=0x42f then s=utf8.char(c+32)..s:sub(utf8.offset(s,2) or #s+1)end end
 return s
end
function Text.clueText(p,c)
 local a,b=c.entities[1],c.entities[2]
 if c.type=='=' or c.type=='!' then if b.group==0 then a,b=b,a end;return subject(p,a)..' '..predicate(p,b,c.type=='!')..'.' end
 if c.type=='e' then return fill(T.NAT_XOR,{subject(p,a)..' '..predicate(p,b),subject(p,a)..' '..predicate(p,c.entities[3])})end
 if c.type=='o' then local first=Text.entity(p,a);if subject(p,a):sub(-1)==',' then first=first..',' end;return fill(T.NAT_PAIR,{first,Text.entity(p,b),predicate(p,c.entities[3]),predicate(p,c.entities[4])})end
 local g=natural(p,c.group);local n=c.difference;local amount=n..' '..g.units[n==1 and 1 or n>=2 and n<=4 and 2 or 3]
 return subject(p,a)..' '..(c.type=='<' and g.less or fill(g.after,{amount}))..' '..Text.entity(p,b)..'.'
end
local function tw(text,font)return paper.text_width and paper.text_width(text,font) or (utf8.len(text) or #text)*(font==4 and 5 or 10)end
local function lh(font)return paper.line_height and paper.line_height(font) or (font==4 and 12 or font==3 and 24 or 28)end
local function th(font)return paper.text_height and paper.text_height(font) or lh(font)-4 end
local function clamp(n,a,b)return math.max(a,math.min(b,n))end
local function truncate(text,font,width)
 if width<=0 then return '' end;if tw(text,font)<=width then return text end
 local out='';for _,c in utf8.codes(text)do local next=out..utf8.char(c);if tw(next..'…',font)>width then break end;out=next end
 return out..'…'
end
local function wrap(text,font,width,maxLines)
 local result={};local line=''
 local function push()result[#result+1]=line;line=''end
 for paragraph in (text..'\n'):gmatch('(.-)\n')do
  for word in paragraph:gmatch('%S+')do
   if line~='' and tw(line..' '..word,font)>width then push()end
   if tw(word,font)>width then
    for _,cp in utf8.codes(word)do local char=utf8.char(cp);if line~='' and tw(line..char,font)>width then push()end;line=line..char end
   else line=line..(line=='' and '' or ' ')..word end
  end
  if line~='' then push()elseif paragraph=='' then result[#result+1]=''end
 end
 if maxLines and #result>maxLines then
  local short={};for i=1,maxLines do short[i]=result[i]end;short[maxLines]=truncate(short[maxLines]..'…',font,width);return short
 end
 return result
end
local function text(x,y,s,font,bold,white)
 paper.text(x,y,s,font,white or false);if bold then paper.text(x+1,y,s,font,white or false)end
end
local function centred(x,width,y,s,font,bold,white)text(x+math.max(0,(width-tw(s,font))//2),y,s,font,bold,white)end
local function title()return string.format(T.NUMBER_TITLE,game.index+1)end
local function goal()
 local categories={};for g=1,game.puzzle.k-1 do categories[#categories+1]=Text.category(game.puzzle,g)end
 return T.BOARD_GOAL..table.concat(categories,', ')..'.'
end
local lastPayload=nil
local function save(force)
 local payload=game:encode();if force or payload~=lastPayload then S.saveFailed=not paper.save('casefiles',payload);if not S.saveFailed then lastPayload=payload end end
 return not S.saveFailed
end
local function hash(b,n)local h=2166136261;for i=1,n or #b do h=((h~b:byte(i))*16777619)&0xffffffff end;return h end
local function u16(n)return string.char(n&255,(n>>8)&255)end
local function u32(n)return string.char(n&255,(n>>8)&255,(n>>16)&255,(n>>24)&255)end
local function get16(b,p)local a,c=b:byte(p,p+1);return a and c and a|(c<<8)end
local function get32(b,p)local a,c,d,e=b:byte(p,p+3);return a and c and d and e and a|(c<<8)|(d<<16)|(e<<24)end
function serialize()
 local payload=game:encode()
 local state=string.char(screens[S.screen],focuses[S.focus],S.selected,S.clue,S.tabCursor,S.cluePopup and 1 or 0,S.victoryPopup and 1 or 0,S.victoryChoice,S.victoryAnnounced and 1 or 0)..u16(S.popupLine)..u16(S.helpLine)..u16(#S.message)..S.message
 local b='CUI'..string.char(1)..u16(#payload)..payload..state;return b..u32(hash(b))
end
local function restore(b)
 if type(b)~='string' or #b<25 or #b>4096 or b:sub(1,4)~='CUI\1' or get32(b,#b-3)~=hash(b,#b-4)then return false end
 local n=get16(b,5);if not n or n<16 or n>1800 or #b<6+n+19 then return false end
 local payload=b:sub(7,6+n);local pos=7+n
 local screen,focus,selected,clue,tab,cp,vp,choice,announced=b:byte(pos,pos+8)
 local popup,help,len=get16(b,pos+9),get16(b,pos+11),get16(b,pos+13)
 if not screens[screenNames[screen]] or not focusNames[focus] or selected>11 or clue>11 or tab>5 or cp>1 or vp>1 or choice>1 or announced>1 or popup>2000 or help>2000 or len>1024 or pos+15+len+3~=#b then return false end
 if not game:decode(payload)or clue>=#game.puzzle.clues or tab>=game.pairCount then return false end
 S.screen=screenNames[screen];S.focus=focusNames[focus];S.selected=selected;S.clue=clue;S.tabCursor=tab;S.cluePopup=cp==1;S.victoryPopup=vp==1;S.victoryChoice=choice;S.victoryAnnounced=announced==1;S.popupLine=popup;S.helpLine=help;S.message=b:sub(pos+15,pos+14+len);return true
end
local function checkVictory()
 if game:solved()and not S.victoryAnnounced then S.victoryAnnounced=true;S.victoryPopup=true;S.victoryChoice=0;S.cluePopup=false end
end
function init(saved,resume)
 game=M.new();assert(game:open(0,0));S.screen='playing';S.focus='grid';S.selected=0;S.clue=0;S.tabCursor=0;S.cluePopup=false;S.popupLine=0;S.helpLine=0;S.victoryPopup=false;S.victoryChoice=0;S.victoryAnnounced=false;S.message='';S.saveFailed=false
 if not restore(saved)then
  game=M.new();assert(game:open(0,0));for _,suffix in ipairs({'','-backup','-temporary'})do if game:decode(paper.load('casefiles'..suffix))then break end end
 end
 if not resume then S.screen='playing';S.cluePopup=false;S.victoryPopup=false;S.victoryAnnounced=false end
 lastPayload=game:encode();checkVictory()
end
local function openCase(level,index)
 if not save(true)then return false end
 if not game:open(level,index)then return false end
 S.clue=0;S.focus='grid';S.tabCursor=0;S.victoryAnnounced=false;S.victoryPopup=false;S.message='';S.screen='playing';S.selected=0;return save(true)
end
local function leave()if save(true)then paper.exit()end end
local function layout(w,h)
 local l=lh(5);local v={themeY=100,bottom=h-56,tabW=104}
 v.storyY=v.themeY+lh(2)+10
 v.goalY=v.storyY+#wrap(Text.themeStory(game.puzzle),3,w-48)*lh(3)+4
 v.clueY=v.goalY+#wrap(goal(),3,w-48)*lh(3)+18
 local pair=game.pairs[game.table+1];local labelRows=1
 for col=0,game.puzzle.n-1 do labelRows=math.max(labelRows,#wrap(Text.item(game.puzzle,pair.b,col),5,34,2))end
 local footer=2*l+14;local headers=(1+labelRows)*l+14
 v.clueH=math.min(210+2*l,math.max(2*l+16,v.bottom-v.clueY-footer-headers-game.puzzle.n*38-12))
 v.tabsY=v.clueY+v.clueH+10;v.labelsY=v.tabsY+l+10;v.gridY=v.labelsY+labelRows*l+2
 v.cell=math.max(20,math.min(58,(w-40-v.tabW-16-80)//game.puzzle.n,(v.bottom-footer-v.gridY)//game.puzzle.n))
 v.gridX=w-20-game.puzzle.n*v.cell;return v
end
local function cluePages(w,h)
 local v=layout(w,h);local l=lh(5);local capacity=v.clueH-l-8;local pages={};local used,first=0,0
 for i,c in ipairs(game.puzzle.clues)do
  local height=math.min(capacity,#wrap(i..'. '..Text.clueText(game.puzzle,c),5,w-52)*l+8)
  if i-1>first and used+height>capacity then pages[#pages+1]={first=first,last=i-1};first=i-1;used=0 end;used=used+height
 end
 pages[#pages+1]={first=first,last=#game.puzzle.clues};return pages
end
local function pageIndex(pages)for i,p in ipairs(pages)do if S.clue>=p.first and S.clue<p.last then return i end end;return 1 end
local function popupLines(w)
 local lines={};for i,c in ipairs(game.puzzle.clues)do
  for _,line in ipairs(wrap(i..'. '..Text.clueText(game.puzzle,c),2,w-56))do lines[#lines+1]={text=line,clue=i-1}end
  if i<#game.puzzle.clues then lines[#lines+1]={text='',clue=-1}end
 end;return lines
end
local function popupRows(h)return math.max(1,(h-56-106-90-lh(5))//(lh(2)+4))end
local function focusCycle()S.focus=S.focus=='grid' and 'clues' or S.focus=='clues' and 'tabs' or 'grid';S.tabCursor=game.table end
local function activate()
 local n=S.selected
 if S.screen=='menu'then
  S.selected=0
  if n==0 then S.screen='playing'
  elseif n==1 then S.screen='playing';S.focus='clues';S.clue=0
  elseif n==2 then S.screen='playing';S.focus='tabs';S.tabCursor=game.table
  elseif n==3 then game:undo();S.message='';save();S.screen='playing'
  elseif n==4 then local wrong=game:wrongCount();S.message=wrong>0 and string.format(T.CHECK_BAD,wrong)or T.CHECK_OK;S.screen='playing'
  elseif n==5 then game:hint();S.message=T.HINT_MSG;save();S.screen='playing';checkVictory()
  elseif n==6 or n==7 then openCase(game.level,(game.index+(n==6 and 1 or 199))%200)
  elseif n==8 then S.screen='levels';S.selected=game.level
  elseif n==9 then S.screen='restart'
  elseif n==10 then S.screen='rules';S.helpLine=0
  else leave()end
 elseif S.screen=='tables'then game.table=n;game.cursor=0;save();S.screen='playing';S.selected=0
 elseif S.screen=='levels'then openCase(n,game.positions[n+1]);S.selected=0
 elseif S.screen=='restart'then
  if save(true)then game:reset();S.victoryAnnounced=false;S.victoryPopup=false;S.message='';save();S.screen='playing'end
 end
 if S.screen=='playing'then S.clue=clamp(S.clue,0,#game.puzzle.clues-1);S.tabCursor=game.table end
end
function event(key)
 if key=='long_back'then leave();return end
 if S.screen=='playing'then
  if S.victoryPopup then
   if key=='up'or key=='down'or key=='left'or key=='right'then S.victoryChoice=1-S.victoryChoice
   elseif key=='back'then S.victoryPopup=false;S.screen='menu';S.selected=0
   elseif key=='confirm'and save(true)then
    if S.victoryChoice==0 then openCase(game.level,(game.index+1)%200)else S.victoryPopup=false;S.screen='menu';S.selected=0 end
   end;return
  end
  if S.cluePopup then
   if key=='back'then S.cluePopup=false;return end
   local rows=popupRows(800);local last=math.max(0,#popupLines(480)-rows);local next=S.popupLine
   if key=='up'then next=next-1 elseif key=='down'then next=next+1 elseif key=='left'then next=next-rows elseif key=='right'or key=='confirm'then next=next==last and 0 or next+rows end
   S.popupLine=clamp(next,0,last);return
  end
  if key=='long_confirm'then focusCycle();return end
  if key=='back'then S.screen='menu';S.selected=0;save(true);return end
  if S.focus=='clues'then
   if key=='long_right'then S.cluePopup=true;S.popupLine=0
   elseif key=='up'then S.clue=(S.clue+#game.puzzle.clues-1)%#game.puzzle.clues
   elseif key=='down'then S.clue=(S.clue+1)%#game.puzzle.clues
   elseif key=='left'or key=='right'then local pages=cluePages(480,800);local next=(pageIndex(pages)-1+(key=='right'and 1 or #pages-1))%#pages+1;S.clue=pages[next].first
   elseif key=='confirm'then game.struck[S.clue+1]=1-game.struck[S.clue+1];save()end;return
  end
  if S.focus=='tabs'then
   if key=='left'or key=='up'then S.tabCursor=(S.tabCursor+game.pairCount-1)%game.pairCount
   elseif key=='right'or key=='down'then S.tabCursor=(S.tabCursor+1)%game.pairCount
   elseif key=='confirm'then S.focus='grid';save(true);return else return end
   game.table=S.tabCursor;S.message='';return
  end
  local n=game.puzzle.n;local r,c=game.cursor//n,game.cursor%n
  if key=='up'then r=(r+n-1)%n elseif key=='down'then r=(r+1)%n elseif key=='left'then c=(c+n-1)%n elseif key=='right'then c=(c+1)%n
  elseif key=='confirm'then S.message='';if not game:cycle()and game.marks[game.table+1][game.cursor+1]==3 then S.message=T.HINT_LOCKED end;save();checkVictory();return else return end
  game.cursor=r*n+c;return
 elseif S.screen=='clues'then
  if key=='up'or key=='left'then S.clue=(S.clue+#game.puzzle.clues-1)%#game.puzzle.clues
  elseif key=='down'or key=='right'then S.clue=(S.clue+1)%#game.puzzle.clues
  elseif key=='confirm'then game.struck[S.clue+1]=1-game.struck[S.clue+1];save()
  elseif key=='back'then S.screen='menu';S.selected=1 end;return
 elseif S.screen=='rules'then
  local lines=wrap(T.RULES_TEXT,2,440);local count=math.max(1,(800-56-104)//(lh(2)+3));local last=math.max(0,#lines-count)
  if key=='up'or key=='left'then S.helpLine=math.max(0,S.helpLine-1)
  elseif key=='down'or key=='right'then S.helpLine=math.min(last,S.helpLine+1)
  elseif key=='back'or key=='confirm'then S.screen='menu';S.selected=10 end;return
 end
 if key=='back'then if S.screen=='menu'then S.screen='playing'else S.screen='menu';S.selected=0 end;return end
 local count=S.screen=='menu'and 12 or S.screen=='tables'and game.pairCount or S.screen=='levels'and 3 or 1
 if key=='up'or key=='left'then S.selected=(S.selected+count-1)%count
 elseif key=='down'or key=='right'then S.selected=(S.selected+1)%count
 elseif key=='confirm'then activate()end
end
local function drawGrid(w,h)
 local v=layout(w,h);local p=game.puzzle;local pair=game.pairs[game.table+1];local l=lh(5)
 text(20,v.themeY,truncate(Text.themeTitle(p),2,w-42),2,true)
 paper.rect(16,v.storyY-6,w-32,v.clueY-v.storyY-4,false,false,2)
 local y=v.storyY
 for _,line in ipairs(wrap(Text.themeStory(p),3,w-48))do text(24,y,line,3);y=y+lh(3)end
 y=v.goalY;for _,line in ipairs(wrap(goal(),3,w-48))do text(24,y,line,3);y=y+lh(3)end
 local pages=cluePages(w,h);local page=pageIndex(pages)
 text(20,v.clueY,string.format(T.BOARD_CLUES,page,#pages),5,true)
 if S.focus=='clues'then paper.rect(16,v.clueY,3,l,true)end
 y=v.clueY+l+4
 for i=pages[page].first,pages[page].last-1 do
  local maxLines=math.max(1,(v.clueY+v.clueH-y-6)//l)
  local lines=wrap((i+1)..'. '..Text.clueText(p,p.clues[i+1]),5,w-52,maxLines);local height=#lines*l+6
  if S.focus=='clues'and i==S.clue then paper.rect(16,y-2,w-32,height,false,false,2)end
  for _,line in ipairs(lines)do text(24,y,line,5);if game.struck[i+1]~=0 then paper.line(24,y+th(5)//2,w-24,y+th(5)//2,1)end;y=y+l end;y=y+8
 end
 local chosen=S.focus=='tabs'and S.tabCursor or game.table;local start=chosen//3*3
 paper.rect(16,v.tabsY-7,w-32,2,true);text(20,v.tabsY,T.TABLES,5,true)
 text(v.gridX,v.tabsY,T.BOARD_FIELD..' '..(game.table+1)..'/'..game.pairCount,5,true)
 local tabY=v.tabsY+l+8;local tabH=2*l+12
 paper.rect(20+v.tabW+7,tabY-4,2,math.max(tabH*3,v.gridY+p.n*v.cell-tabY),true)
 for i=start,math.min(start+2,game.pairCount-1)do
  local yy=tabY+(i-start)*tabH;local q=game.pairs[i+1];local active=S.focus=='tabs'and i==S.tabCursor or S.focus~='tabs'and i==game.table
  paper.rect(16,yy,v.tabW,tabH-5,false,false,2)
  if active then paper.rect(16+v.tabW-5,yy+1,5,tabH-7,true)end
  text(23,yy+4,truncate((i+1)..'. '..Text.category(p,q.a),5,v.tabW-14),5)
  text(23,yy+4+l,truncate(Text.category(p,q.b),5,v.tabW-14),5)
 end
 local x0,gy,pitch=v.gridX,v.gridY,v.cell
 for col=0,p.n-1 do
  local lines=wrap(Text.item(p,pair.b,col),5,pitch-4,2);local yy=gy-2-#lines*l
  for _,line in ipairs(lines)do centred(x0+col*pitch,pitch,yy,line,5);yy=yy+l end
 end
 for row=0,p.n-1 do
  local name=truncate(Text.item(p,pair.a,row),5,x0-(20+v.tabW+16)-8)
  text(x0-8-tw(name,5),gy+row*pitch+(pitch-th(5))//2,name,5)
 end
 for j=0,p.n do paper.rect(x0+j*pitch,gy,3,p.n*pitch+3,true);paper.rect(x0,gy+j*pitch,p.n*pitch+3,3,true)end
 for row=0,p.n-1 do for col=0,p.n-1 do
  local x,yy=x0+col*pitch,gy+row*pitch;local c=row*p.n+col;local mark=game.marks[game.table+1][c+1]
  local cx,cy=x+pitch//2,yy+pitch//2;local r=math.max(4,pitch//5)
  if mark==1 then paper.line(cx-r,cy-r,cx+r,cy+r,2);paper.line(cx+r,cy-r,cx-r,cy+r,2)
  elseif mark==2 or mark==3 then paper.line(cx-r,cy,cx-r//3,cy+r,3);paper.line(cx-r//3,cy+r,cx+r,cy-r,3);if mark==3 then paper.line(cx-r,cy+r+4,cx+r,cy+r+4,2)end
  elseif game:ruledOut(game.table,row,col)then paper.rect(cx-1,cy-1,3,3,true)end
  if game:conflict(game.table,row,col)then paper.rect(x+5,yy+5,pitch-9,pitch-9,false,false,1)end
  if S.focus=='grid'and c==game.cursor then paper.rect(x+3,yy+3,pitch-5,pitch-5,false,false,3)end
 end end
 y=gy+p.n*pitch+8;local detail=Text.item(p,pair.a,game.cursor//p.n)..' / '..Text.item(p,pair.b,game.cursor%p.n)
 local status=S.saveFailed and T.SAVE_ERROR or game:solved()and T.SOLVED or S.message
 for _,line in ipairs(wrap(detail,5,p.n*pitch,status==''and 2 or 1))do centred(x0,p.n*pitch,y,line,5);y=y+l end
 if status~=''and y+l<=v.bottom then text(20,y,truncate(status,5,w-40),5)end
end
local function roundedBox(x,y,width,height,r,white,outline)
 paper.rect(x+r,y,width-2*r,height,true,white);paper.rect(x,y+r,width,height-2*r,true,white)
 for _,point in ipairs({{x+r,y+r},{x+width-r-1,y+r},{x+r,y+height-r-1},{x+width-r-1,y+height-r-1}})do paper.circle(point[1],point[2],r,true,white)end
 if outline then
  for _,point in ipairs({{x+r,y+r},{x+width-r-1,y+r},{x+r,y+height-r-1},{x+width-r-1,y+height-r-1}})do paper.circle(point[1],point[2],r,false,false,outline)end
  paper.rect(x+r,y,width-2*r,height,true,white);paper.rect(x,y+r,width,height-2*r,true,white)
  paper.line(x+r,y,x+width-r-1,y,outline);paper.line(x+r,y+height-1,x+width-r-1,y+height-1,outline)
  paper.line(x,y+r,x,y+height-r-1,outline);paper.line(x+width-1,y+r,x+width-1,y+height-r-1,outline)
 end
end
local function popupHeader(x,y,width)
 local tiles=(width-32)//16;local left=x+(width-tiles*16)//2;local bitmap=string.rep('8888222288882222',4)
 for row=0,2 do for col=0,tiles-1 do paper.bitmap(left+col*16,y+2+row*16,16,bitmap)end end
end
local function drawCluePopup(w,h)
 local x,y,width,height=14,106,w-28,h-56-106
 roundedBox(x,y,width,height,12,true,3);popupHeader(x,y,width);centred(x,width,y+10,truncate(title()..' — '..T.CLUES,2,width-28),2)
 local lines=popupLines(w);local rows=popupRows(h);S.popupLine=clamp(S.popupLine,0,math.max(0,#lines-rows));local yy=y+62
 for i=S.popupLine+1,math.min(#lines,S.popupLine+rows)do
  text(x+14,yy,lines[i].text,2)
  if lines[i].clue>=0 and game.struck[lines[i].clue+1]~=0 then paper.line(x+14,yy+th(2)//2,x+width-14,yy+th(2)//2,1)end
  yy=yy+lh(2)+4
 end
 text(x+14,y+height-lh(5)-10,truncate(T.POPUP_SCROLL,5,width-28),5)
end
local function drawVictory(w,h)
 local l=lh(2)+4;local buttonH=l+18;local height=68+2*l+2*buttonH+24;local x,width=24,w-48;local y=(h-48-height)//2
 roundedBox(x,y,width,height,12,true,3);popupHeader(x,y,width);centred(x,width,y+10,title(),2)
 local yy=y+62;for _,line in ipairs(wrap(S.saveFailed and T.SAVE_ERROR or T.VICTORY_MESSAGE,2,width-32,2))do text(x+16,yy,line,2);yy=yy+l end
 local by=y+68+2*l
 for i,label in ipairs({T.NEXT,T.VICTORY_MENU})do local active=i-1==S.victoryChoice
  roundedBox(x+14,by,width-28,buttonH,6,not active,active and nil or 2);centred(x+14,width-28,by+8,truncate(label,2,width-48),2,false,active);by=by+buttonH+6
 end
end
local function drawMenu(w,h)
 local top=110
 if S.screen=='menu'then text(20,top,string.format(T.PROGRESS,game:completedCount(game.level)),5);top=top+lh(5)+10 end
 local count=S.screen=='menu'and #menu or S.screen=='tables'and game.pairCount or 3
 local pitch=math.max(42,lh(2)+18);local pageRows=math.max(1,(h-56-top)//pitch);local first=S.selected//pageRows*pageRows
 for i=first,math.min(count-1,first+pageRows-1)do
  local label
  if S.screen=='menu'then label=menu[i+1]elseif S.screen=='levels'then label=levels[i+1]else local pair=game.pairs[i+1];label=Text.category(game.puzzle,pair.a)..' / '..Text.category(game.puzzle,pair.b)end
  local y=top+(i-first)*pitch;local active=i==S.selected
  paper.rect(16,y,w-32,pitch-5,active,false,2);text(28,y+7,truncate(label,2,w-60),2,false,active)
 end
end
function render(w,h)
 paper.header(title());text(w-20-tw(levels[game.level+1],3),54,levels[game.level+1],3)
 local holds=S.screen=='playing'and not S.cluePopup and not S.victoryPopup
 if paper.controls then paper.controls(holds,holds and S.focus=='clues',S.screen~='playing')end
 if S.screen=='playing'then drawGrid(w,h);if S.cluePopup then drawCluePopup(w,h)end;if S.victoryPopup then drawVictory(w,h)end
 elseif S.screen=='rules'then
  local lines=wrap(T.RULES_TEXT,2,w-40);local rows=math.max(1,(h-56-104)//(lh(2)+3));S.helpLine=clamp(S.helpLine,0,math.max(0,#lines-rows))
  for i=S.helpLine+1,math.min(#lines,S.helpLine+rows)do text(20,104+(i-S.helpLine-1)*(lh(2)+3),lines[i],2)end
 elseif S.screen=='clues'then
  local y=108;text(20,y,string.format(T.CLUE_COUNT,S.clue+1,#game.puzzle.clues),2);y=y+lh(2)+12
  for _,value in ipairs({Text.themeStory(game.puzzle),T.GOAL})do for _,line in ipairs(wrap(value,5,w-40,3))do text(20,y,line,5);y=y+lh(5)end;y=y+6 end
  paper.line(20,y,w-20,y,1);y=y+12
  for _,line in ipairs(wrap(Text.clueText(game.puzzle,game.puzzle.clues[S.clue+1]),2,w-40,math.max(1,(h-56-y)//lh(2))))do text(20,y,line,2);if game.struck[S.clue+1]~=0 then paper.line(20,y+th(2)//2,w-20,y+th(2)//2,1)end;y=y+lh(2)end
 elseif S.screen=='restart'then
  local y=112;for _,line in ipairs(wrap(T.RESET_QUESTION,2,w-40,4))do text(20,y,line,2);y=y+lh(2)+3 end
 else drawMenu(w,h)end
 if S.screen=='playing'then
  if S.victoryPopup then paper.hints(T.MENU,T.SELECT,T.UP,T.DOWN)
  elseif S.cluePopup then paper.hints(T.BACK,T.NEXT_SHORT,T.UP,T.DOWN)
  else paper.hints(T.MENU,S.focus=='grid'and T.MARK or S.focus=='clues'and T.STRIKE or T.BOARD_FIELD,T.LEFT,T.RIGHT)end
 elseif S.screen=='clues'then paper.hints(T.BACK,game.struck[S.clue+1]~=0 and T.RESTORE or T.STRIKE,T.PREV,T.NEXT_SHORT)
 else paper.hints(T.BACK,S.screen=='restart'and T.YES or T.SELECT,T.UP,T.DOWN)end
end

