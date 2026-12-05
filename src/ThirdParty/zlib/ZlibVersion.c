/* Retail EXE/zlib.dll (Gilles Vollant, 2002-03-13) returns "1.1.4".
 * DALib hardcodes that string into deflateInit_/inflateInit_ and does not
 * import zlibVersion, but GetProcAddress("zlibVersion") should match. */

const char* __stdcall FreelancerZlibVersion(void)
{
    return "1.1.4";
}
