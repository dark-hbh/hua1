#pragma once

#include <iosfwd>
#include <string>

#include "app/runtime/runtime_state.h"
#include "core/types.h"
#include "domain/entities.h"

namespace hospital::app::runtime {

bool RunRegistrationMenu(RuntimeState& s,
                         std::istream& in,
                         std::ostream& out,
                         const domain::Account& account,
                         const std::string& current_date);
bool RunConsultationMenu(RuntimeState& s,
                         std::istream& in,
                         std::ostream& out,
                         const domain::Account& account,
                         const std::string& current_date);
bool RunInventoryMenu(RuntimeState& s,
                      std::istream& in,
                      std::ostream& out,
                      const domain::Account& account);
bool RunInpatientMenu(RuntimeState& s,
                      std::istream& in,
                      std::ostream& out,
                      const domain::Account& account);
bool RunReportsMenu(RuntimeState& s,
                    std::istream& in,
                    std::ostream& out,
                    const domain::Account& account);
bool RunDataIoMenu(RuntimeState& s,
                   std::istream& in,
                   std::ostream& out,
                   const domain::Account& account);
bool RunDoctorManagementMenu(RuntimeState& s,
                             std::vector<domain::Account>* accounts,
                             std::istream& in,
                             std::ostream& out,
                             const domain::Account& account);

}  // namespace hospital::app::runtime
