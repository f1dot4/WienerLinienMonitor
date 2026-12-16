#include "config.h"
#include "screen.h"
#include "traffic.h"

TraficManager& TraficManager::getInstance() {
    static TraficManager instance;
    return instance;
}

TraficManager::TraficManager(): shift_cnt(0), countdown_idx(0), p_trafic_clock(nullptr) {
    this->internal_mutex = xSemaphoreCreateRecursiveMutex();
}

Monitor* findMonitor(std::vector<Monitor>& monitors, const String& line_name, const String& stop_name) {
    for (auto& m : monitors) {
        if (m.line == line_name && m.stop == stop_name) {
            return &m;
        }
    }
    return nullptr;
}

std::vector<String> splitCommaTokens(const String& input) {
    std::vector<String> tokens;
    int start = 0;
    int comma = input.indexOf(',', start);
    while (comma != -1) {
        String tok = input.substring(start, comma);
        tok.trim();
        if (tok.length() > 0) {
            tokens.push_back(tok);
        }
        start = comma + 1;
        comma = input.indexOf(',', start);
    }
    String last = input.substring(start);
    last.trim();
    if (last.length() > 0) {
        tokens.push_back(last);
    }
    return tokens;
}

std::vector<String> uniqueCommaTokens(const String& input) {
    std::vector<String> unique_tokens;
    for (const auto& tok : splitCommaTokens(input)) {
        bool exists = false;
        for (const auto& existing : unique_tokens) {
            if (existing == tok) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            unique_tokens.push_back(tok);
        }
    }
    return unique_tokens;
}

String joinTokens(const std::vector<String>& tokens, const char* separator) {
    String result;
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i > 0) {
            result += separator;
        }
        result += tokens[i];
    }
    return result;
}

std::vector<Monitor> buildMonitorSlots(
    const std::vector<Monitor>& parsed_monitors,
    const std::vector<String>& monitor_source_ids,
    const std::vector<String>& configured_tokens
) {
    if (configured_tokens.empty() || parsed_monitors.empty()) {
        return parsed_monitors;
    }

    std::map<String, int> token_total;
    for (const auto& tok : configured_tokens) {
        token_total[tok]++;
    }

    std::map<String, int> token_used;
    std::vector<Monitor> ordered_slots;
    ordered_slots.reserve(configured_tokens.size());

    for (const auto& tok : configured_tokens) {
        int occurrence_idx = token_used[tok]++;
        bool is_fixed_slot = token_total[tok] > 1;

        for (size_t m_idx = 0; m_idx < parsed_monitors.size(); ++m_idx) {
            if (m_idx < monitor_source_ids.size() && monitor_source_ids[m_idx] == tok) {
                Monitor slot = parsed_monitors[m_idx];
                if (is_fixed_slot) {
                    slot.slot_cycling = false;
                    slot.slot_fixed_vehicle_idx = occurrence_idx;
                } else {
                    slot.slot_cycling = true;
                    slot.slot_fixed_vehicle_idx = -1;
                }
                ordered_slots.push_back(slot);
            }
        }
    }

    return ordered_slots;
}

TrafficClock::TrafficClock(long ms_perCountdown, long cd_perIterations, long it_perHour)
    : kMillisecondsPerCountdown(ms_perCountdown),
      kCountdownsPerIteration(cd_perIterations),
      kIterationsPerHour(it_perHour) {
    Reset();
}

unsigned long TrafficClock::Milliseconds() const {
    return millis() - start_time_;
}

long TrafficClock::GetTotalCountdown() const {
    unsigned long totalMilliseconds = Milliseconds();
    return totalMilliseconds / kMillisecondsPerCountdown;
}

long TrafficClock::GetTotalIteration() const {
    return GetTotalCountdown() / kCountdownsPerIteration;
}

void TrafficClock::Reset() {
    start_time_ = millis();
}

long TrafficClock::GetCountdown() const {
    long seconds = GetTotalCountdown() % kCountdownsPerIteration;
    return seconds;
}

long TrafficClock::GetIteration() const {
    long iterations = GetTotalIteration() % kIterationsPerHour;
    return iterations;
}

long TrafficClock::GetFullCycle() const {
    long cycle = GetTotalIteration() / kIterationsPerHour;
    return cycle;
}

void TrafficClock::PrintTime() const {
    Serial.print("Time: ");
    Serial.print(GetFullCycle());
    Serial.print(":");
    Serial.print(GetIteration());
    Serial.print(":");
    Serial.print(GetCountdown());
    Serial.print(".");
    Serial.println(Milliseconds());
}

template<typename T>
std::vector<T> cyclicSubset(const std::vector<T>& input, size_t N, size_t start) {
  std::vector<T> result;
  size_t size = input.size();

  // If the input vector is empty or N is 0, return an empty result.
  if (input.empty() || N == 0) {
    return result;
  }

  // Let's start with the start element and add elements to the result.
  for (size_t i = start; i < start + N; ++i) {
    result.push_back(input[i % size]);
  }

  return result;
}

TraficManager::~TraficManager() {
    deleteClock();
}

bool TraficManager::hasClock() {
    return p_trafic_clock != nullptr;
}

void TraficManager::deleteClock() {
    if (hasClock()) {
        delete p_trafic_clock;
        p_trafic_clock = nullptr;
    }
}

void TraficManager::createClock() {
    Screen& screen = Screen::getInstance();
    const int& cnt_countdows = NUMBER_COUNTDOWNS;
    double f_size;
    if (all_trafic_set.size() == 1 && all_trafic_set[0].slot_cycling) {
        if (all_trafic_set[0].vehicles.size() > 2*screen.GetNumberRows()) {
            f_size = 2*screen.GetNumberRows();
        } else {
            f_size = static_cast<double>(all_trafic_set[0].vehicles.size());
        }
    } else {
        f_size = static_cast<double>(all_trafic_set.size());
    }
    double f_sceen_cells = static_cast<double>(screen.GetNumberRows());

    long iterations_cnt = static_cast<long>(ceil(f_size / f_sceen_cells));
    if (iterations_cnt < 1) iterations_cnt = 1;

    long iteration_ms = DATA_UPDATE_DELAY / iterations_cnt;
    long countdown_ms = iteration_ms / cnt_countdows;
    p_trafic_clock = new TrafficClock(
        countdown_ms + ADDITIONAL_COUNTDOWN_DELAY,
        cnt_countdows,
        iterations_cnt
    );

}

BaseType_t TraficManager::acquire(){
    return xSemaphoreTakeRecursive(this->internal_mutex, portMAX_DELAY);
}

void TraficManager::release(){
    if (this->internal_mutex != NULL) {
        xSemaphoreGiveRecursive(this->internal_mutex);
    }
}

bool TraficManager::has_data() {
  return !all_trafic_set.empty();
}

std::vector<Monitor> TraficManager::get_snapshot() {
    std::vector<Monitor> snapshot;
    if (this->acquire() == pdTRUE) {
        snapshot = this->all_trafic_set;
        this->release();
    }
    return snapshot;
}

// Block 1: Update Traffic Data
void TraficManager::update(const std::vector<Monitor>& vec) {
    Screen& screen = Screen::getInstance();
    prev_iterations = 0;
    ever_updated = true;
    if (vec.size() > 0){
        Serial.printf("Updating data with %d monitors:\n", vec.size());
        for (auto& monitor : vec) {
            Serial.printf("  Monitor for %s towards %s.\n", monitor.line, monitor.towards);
        }
    }
    if (hasClock()) {
        const int trafic_set_size = static_cast<int>(vec.size());

        int rows_in_screen_cnt = std::min(screen.GetNumberRows(), trafic_set_size);
        auto currentTraficSubset = cyclicSubset(all_trafic_set, rows_in_screen_cnt, shift_cnt);
        auto futureTraficSubset = cyclicSubset(vec, rows_in_screen_cnt, shift_cnt);

        sortTrafic(currentTraficSubset);
        sortTrafic(futureTraficSubset);
        SelectiveReset(currentTraficSubset, futureTraficSubset);
    }
    all_trafic_set = vec;
}

void TraficManager::updateScreen() {
    Screen& screen = Screen::getInstance();
    Configuration& config = Configuration::getInstance();
    if (!this->has_data()) {
        screen.DrawCenteredText(ever_updated ? "No Real-Time information available." : "Loading departures...");
        return;
    }
    const int32_t number_text_lines = config.get_number_lines();
    const int trafic_set_size = static_cast<int>(all_trafic_set.size());
    // Dynamic Row adjustment of screen
    const int num_rows_old = screen.GetNumberRows();
    if (trafic_set_size < number_text_lines) {
        if (trafic_set_size == 1 && all_trafic_set[0].slot_cycling && !all_trafic_set[0].vehicles.empty()) {
            if (all_trafic_set[0].vehicles.size() < number_text_lines) {
                screen.SetRowCount(all_trafic_set[0].vehicles.size());
            } else {
                screen.SetRowCount(number_text_lines);
            }
        } else {
            screen.SetRowCount(trafic_set_size);
        }
    } else {
        screen.SetRowCount(number_text_lines);
    }
    const int cnt_screen_rows = screen.GetNumberRows();
    int rows_in_screen_cnt = std::min(cnt_screen_rows, trafic_set_size);
    auto currentTraficSubset = cyclicSubset(all_trafic_set, rows_in_screen_cnt, shift_cnt);
    if(num_rows_old != cnt_screen_rows){
        deleteClock();
        createClock();
    }
    sortTrafic(currentTraficSubset);

    if (!hasClock()) {
        createClock();
    } else {
        long cur_iterations = p_trafic_clock->GetIteration();
        countdown_idx = p_trafic_clock->GetCountdown();
        if (cur_iterations != prev_iterations) {
            prev_iterations = cur_iterations;
            auto futureSubset = cyclicSubset(all_trafic_set, rows_in_screen_cnt, shift_cnt + cnt_screen_rows);

            sortTrafic(futureSubset);
            SelectiveReset(currentTraficSubset, futureSubset);
            shift_cnt += cnt_screen_rows;
        }
        DrawTraficOnScreen(currentTraficSubset);
    }
}

void TraficManager::SelectiveReset(const std::vector<Monitor>& currentTraficSubset, const std::vector<Monitor>& futureSubset) {
    Screen& screen = Screen::getInstance();
    if (currentTraficSubset.size() == futureSubset.size()) {

      size_t size = futureSubset.size();
      std::vector<bool> isNeedReset(size, true);
      for (size_t i = 0; i < size; ++i) {
        if (currentTraficSubset[i].traffic_info.description.isEmpty() || futureSubset[i].traffic_info.description.isEmpty()) {
          isNeedReset[i] = true;
        } else if (currentTraficSubset[i].traffic_info.description == futureSubset[i].traffic_info.description) {
          isNeedReset[i] = false;
        }
      }

      // update only for difrent names
      if (currentTraficSubset.size() > 1) {
        screen.SelectiveResetScroll(isNeedReset);
      }
    }
}

void TraficManager::sortTrafic(std::vector<Monitor>& v) {
    for (const auto& m : v) {
        if (!m.slot_cycling) {
            // Preserve user-configured slot order when any fixed-arrival slot is present.
            return;
        }
    }
    std::stable_sort(
        v.begin(), v.end(),
        [](const Monitor& a, const Monitor& b) {
          if (a.vehicles.empty() || b.vehicles.empty()) {
            return !a.vehicles.empty();
          }
          return a.vehicles[0].countdown < b.vehicles[0].countdown;
        }
    );
}

String TraficManager::GetValidCountdown(const std::vector<Vehicle>& c, size_t index) {
    if (c.empty()) {
      return String();
    }

    size_t best_index = std::min(index, c.size() - 1);
    return String(c[best_index].countdown, DEC);
}

void TraficManager::DrawTraficOnScreen(const std::vector<Monitor>& currentTrafficSubset) {
    Screen& screen = Screen::getInstance();
    if (currentTrafficSubset.empty()) {
        screen.DrawCenteredText("No Real-Time information available.");
    } else {
        // Get the number of lines to display
        size_t numLines = screen.GetNumberRows();

        // Iterate through each line on the screen
        std::vector<ScreenEntity> vec_screen_entity;
        // generate entity
        for (size_t i = 0; i < numLines; ++i) {
            ScreenEntity monitor;
            std::vector<String> clean_str;
            bool accessibility = false;
            bool airport = false;
            bool ramp = false;
            for (size_t x = 0; x < TEXT_ROWS_PER_MONITOR; ++x) {
                clean_str.push_back("");
                clean_str.push_back("");
            }

            // Check if there's at least one monitor in the subset
            String towards_display;
            String traffic_info_display;
            if (currentTrafficSubset.size() == 1 && currentTrafficSubset[0].slot_cycling) {
                // Only one cycling monitor - display its upcoming vehicles across rows
                const Monitor& currentMonitor = currentTrafficSubset[0];
                const auto& vehicles = currentMonitor.vehicles;
                int vehicle_idx;
                if (screen.GetNumberRows() == vehicles.size()) {
                    //Ignore countdown index because all data is displayed on one page
                    vehicle_idx = i;
                } else {
                    vehicle_idx = i + numLines*countdown_idx;
                }
                if (vehicle_idx < vehicles.size()) {
                    int has_traffic_info = currentMonitor.traffic_info.description.length();
                    if (has_traffic_info){
                        // traffic_info_display = currentMonitor.traffic_info.description;
                        traffic_info_display = currentMonitor.traffic_info.GetFullString();
                    } else {
                        traffic_info_display = currentMonitor.stop;
                    }                
                    if (!vehicles.empty()) {
                        const Vehicle& vehicle = currentMonitor.vehicles[vehicle_idx];
                        monitor.right_txt = vehicle.line;

                        if (vehicle.countdown <= 0) {
                            if ((millis() / 1000) % 2) {
                                monitor.left_txt = String("◱");
                            } else {
                                monitor.left_txt = String("◳");
                            }
                        } else {
                            monitor.left_txt = String(vehicle.countdown, DEC);
                        }
                        accessibility = vehicle.is_barrier_free;
                        airport = vehicle.is_airport;
                        ramp = vehicle.has_folding_ramp;
                        if (has_traffic_info) {
                            towards_display = currentMonitor.stop + " - " + vehicle.towards;
                        } else {
                            towards_display = vehicle.towards;
                        }
                    } else {
                        accessibility = currentMonitor.is_barrier_free;
                        if (has_traffic_info) {
                            towards_display = currentMonitor.stop + " - " + currentMonitor.towards;
                        } else {
                            towards_display = currentMonitor.towards;
                        }
                    }
                }
            } else {
                if (i >= currentTrafficSubset.size()) {
                    break;
                }

                const Monitor& currentMonitor = currentTrafficSubset[i];
                int has_traffic_info = currentMonitor.traffic_info.description.length();
                if (has_traffic_info){
                    // traffic_info_display = currentMonitor.traffic_info.description;
                    traffic_info_display = currentMonitor.traffic_info.GetFullString();
                } else {
                    traffic_info_display = currentMonitor.stop;
                }

                bool has_vehicle_for_slot = false;
                size_t idx = 0;
                if (!currentMonitor.vehicles.empty()) {
                    if (!currentMonitor.slot_cycling && currentMonitor.slot_fixed_vehicle_idx >= 0) {
                        size_t fixed_idx = static_cast<size_t>(currentMonitor.slot_fixed_vehicle_idx);
                        if (fixed_idx < currentMonitor.vehicles.size()) {
                            idx = fixed_idx;
                            has_vehicle_for_slot = true;
                        }
                    } else {
                        idx = countdown_idx % currentMonitor.vehicles.size();
                        has_vehicle_for_slot = true;
                    }
                }
                // Set the right text
                monitor.right_txt = currentMonitor.line;

                if (has_vehicle_for_slot) {
                    const Vehicle& vehicle = currentMonitor.vehicles[idx];
                    if (vehicle.countdown <= 0) {
                        if ((millis() / 1000) % 2) {
                          monitor.left_txt = String("◱");
                        } else {
                          monitor.left_txt = String("◳");
                        }
                    } else {
                        monitor.left_txt = String(vehicle.countdown, DEC);
                    }
                    accessibility = vehicle.is_barrier_free;
                    ramp = vehicle.has_folding_ramp;
                    airport = vehicle.is_airport;
                    if (has_traffic_info) {
                        towards_display = currentMonitor.stop + " - " + vehicle.towards;
                    } else {
                        towards_display = vehicle.towards;
                    }
                } else {
                    monitor.left_txt = String("--");
                    accessibility = currentMonitor.is_barrier_free;
                    if (has_traffic_info) {
                        towards_display = currentMonitor.stop + " - " + currentMonitor.towards;
                    } else {
                        towards_display = currentMonitor.towards;
                    }
                }
            }

            clean_str[0] = towards_display;
            if (traffic_info_display.length()) {
                clean_str[1] = traffic_info_display;
            }
            monitor.lines = clean_str;
            monitor.is_barrier_free = accessibility;
            monitor.has_folding_ramp = ramp;
            monitor.is_airport = airport;
            vec_screen_entity.push_back(monitor);
        }
        // render entity
        screen.SetRows(vec_screen_entity);
    }
}
