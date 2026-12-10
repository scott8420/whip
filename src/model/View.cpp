#include "model/View.hpp"
#include "model/Help.hpp"

#include "json.hpp"

// model/View.cpp -- the fold choices and their file. No GTK.

namespace whip::model {

std::string fold_key(const Drive& d) {
    return d.serial.empty() ? "path:" + d.dev.path : "serial:" + d.serial;
}

bool fold_default(const Drive& d) { return is_apple_helper(d); }

bool Folds::folded(const Drive& d) const {
    const auto it = m_choices.find(fold_key(d));
    return it == m_choices.end() ? fold_default(d) : it->second;
}

void Folds::set(const Drive& d, bool folded) {
    const std::string k = fold_key(d);
    if (folded == fold_default(d)) m_choices.erase(k);
    else                           m_choices[k] = folded;
}

std::string Folds::to_json() const {
    nlohmann::json j = nlohmann::json::object();
    nlohmann::json f = nlohmann::json::object();
    for (const auto& [k, v] : m_choices) f[k] = v;
    j["folded"] = f;
    return j.dump(2) + "\n";
}

bool Folds::from_json(std::string_view text, std::string* why) {
    m_choices.clear();
    const auto j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        if (why) *why = "not a JSON object";
        return false;
    }
    if (auto it = j.find("folded"); it != j.end() && it->is_object())
        for (const auto& [k, v] : it->items())
            if (v.is_boolean()) m_choices[k] = v.get<bool>();
    return true;
}

}  // namespace whip::model
