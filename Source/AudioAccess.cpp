#include "License.h"
bool r7AudioAccess(const r7license::LicenseState& state) noexcept {
    r7license::LicenseState::AudioPermit permit;
    state.readAudioPermit(permit);
    return permit.accepts();
}
