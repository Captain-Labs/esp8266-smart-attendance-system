/**
 * ================================================================
 *  SMART IoT ATTENDANCE SYSTEM — GOOGLE APPS SCRIPT BACKEND
 * ================================================================
 * 
 *  SETUP INSTRUCTIONS:
 *  1. Open a new Google Sheet (e.g., "Attendance Records").
 *  2. In Google Sheets, click Extensions -> Apps Script.
 *  3. Replace all code in Code.gs with this script.
 *  4. Click "Save" (disk icon).
 *  5. Click "Deploy" -> "New deployment".
 *  6. Select type: "Web app".
 *  7. Configuration:
 *     - Description: "Attendance System Backend"
 *     - Execute as: "Me"
 *     - Who has access: "Anyone" (CRITICAL!)
 *  8. Click "Deploy", authorize permissions, and copy the Web App URL.
 *  9. Paste the Web App URL into your ESP8266 Web Settings or code.
 * ================================================================
 */

function doGet(e) {
  try {
    var sheet = SpreadsheetApp.getActiveSpreadsheet().getActiveSheet();
    
    // Create Header Row if sheet is blank
    if (sheet.getLastRow() === 0) {
      sheet.appendRow(["Timestamp", "ID", "Name", "Date", "Time", "Status"]);
      sheet.getRange(1, 1, 1, 6).setFontWeight("bold").setBackground("#00d28c").setFontColor("#001a0e");
      sheet.setFrozenRows(1);
    }
    
    // Extract Query Parameters from ESP8266 GET Request
    var timestamp = e.parameter.timestamp || new Date().toLocaleString();
    var id        = e.parameter.roll      || "Unknown";
    var name      = e.parameter.name      || "Unknown";
    var date      = e.parameter.date      || "";
    var time      = e.parameter.time      || "";
    var type      = e.parameter.type      || "IN";
    
    // Append Record Row to Google Sheet
    sheet.appendRow([timestamp, id, name, date, time, type]);
    
    // Optional: Highlight IN rows green and OUT rows orange
    var lastRow = sheet.getLastRow();
    if (type === "IN") {
      sheet.getRange(lastRow, 6).setBackground("#e6fffa").setFontColor("#008a5e").setFontWeight("bold");
    } else {
      sheet.getRange(lastRow, 6).setBackground("#fff5f5").setFontColor("#e53e3e").setFontWeight("bold");
    }
    
    return ContentService.createTextOutput("SUCCESS: Record Logged").setMimeType(ContentService.MimeType.TEXT);
    
  } catch (error) {
    return ContentService.createTextOutput("ERROR: " + error.toString()).setMimeType(ContentService.MimeType.TEXT);
  }
}
