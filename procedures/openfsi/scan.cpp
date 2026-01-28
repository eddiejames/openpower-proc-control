/**
 * Copyright (C) 2017 IBM Corporation
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "registration.hpp"

#include <org/open_power/Proc/FSI/error.hpp>
#include <phosphor-logging/elog-errors.hpp>
#include <phosphor-logging/log.hpp>

#include <filesystem>
#include <fstream>
#include <regex>

namespace openpower
{
namespace openfsi
{

using namespace phosphor::logging;
namespace fsi_error = sdbusplus::org::open_power::Proc::FSI::Error;

constexpr auto masterPath = "/sys/class/fsi-master/";
constexpr auto masterCalloutPath = "/sys/class/fsi-master/fsi0/slave@00:00/raw";
constexpr auto controllerPath = "/sys/class/fsi-controller/";
constexpr auto controllerCalloutPath = "/dev/fsi/cfam0";

/**
 * Writes a 1 to the sysfs file passed in to trigger
 * the device driver to do an FSI scan.
 *
 * @param[in] path - the sysfs path to write a 1 to
 */
static void doScan(const std::string& path)
{
    std::ofstream file;

    file.exceptions(std::ofstream::failbit | // logic error on operation
                    std::ofstream::badbit |  // read/write error on operation
                    std::ofstream::eofbit);  // end of file reached
    try
    {
        file.open(path);
        file << "1";
    }
    catch (const std::exception& e)
    {
        auto err = errno;
        throw std::system_error(err, std::generic_category());
    }
}

/**
 * Performs an FSI master scan followed by an FSI hub scan.
 * This is where the device driver detects which chips are present.
 *
 * This is unrelated to scanning a ring out of a chip.
 */
void scan()
{
    auto calloutPath = masterCalloutPath;
    auto classPath = masterPath;
    std::regex exp{"slave@([0-9]{2}):([0-9]{2})", std::regex::extended};
    bool anyCfam = false;

    if (std::filesystem::exists(controllerPath))
    {
        calloutPath = controllerCalloutPath;
        classPath = controllerPath;
        exp = "cfam([-s]*)([0-9]+)";
    }

    // Note: Currently the FSI device driver will always return success on both
    // the master and hub scans.  The only way we can detect something
    // went wrong is if the master scan didn't create the hub scan file, so
    // we will check for that.
    // It is possible the driver will be updated in the future to actually
    // return a failure so the code will still check for them.

    try
    {
        for (auto& controllerDir :
             std::filesystem::directory_iterator(classPath))
        {
            auto scanPath = controllerDir.path() / "rescan";

            doScan(scanPath);

            for (auto& cfamDir :
                 std::filesystem::directory_iterator(controllerDir))
            {
                std::string path = cfamDir.path();
                std::smatch match;

                if (std::regex_search(path, match, exp))
                {
                    anyCfam = true;
                    break;
                }
            }
        }
    }
    catch (const std::system_error& e)
    {
        log<level::ERR>("Failed to run the FSI master scan");

        using metadata = org::open_power::Proc::FSI::MasterDetectionFailure;

        elog<fsi_error::MasterDetectionFailure>(
            metadata::CALLOUT_ERRNO(e.code().value()),
            metadata::CALLOUT_DEVICE_PATH(calloutPath));
    }

    if (!anyCfam)
    {
        log<level::ERR>("The FSI master scan did not create a cfam file");

        using metadata = org::open_power::Proc::FSI::MasterDetectionFailure;

        elog<fsi_error::MasterDetectionFailure>(
            metadata::CALLOUT_ERRNO(0),
            metadata::CALLOUT_DEVICE_PATH(calloutPath));
    }
}

REGISTER_PROCEDURE("scanFSI", scan)

} // namespace openfsi
} // namespace openpower
