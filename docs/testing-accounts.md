# Test Boltmail with your own accounts

Do this before launch. Start with a mailbox you can afford to make mistakes in, then move to your daily one. You sign in yourself. Passwords go only into Google’s or Microsoft’s own page, or into Boltmail’s **Other mailbox** form.

Start the app with `dist\Boltmail.exe`. Windows may show a warning because this build is not signed.

## 1. IMAP (about 5 minutes, easiest)

1. Create an app password at your mail host, if it offers them.
2. In Boltmail choose **Other mailbox**, enter the address and app password, then **Find servers**.
3. Check the server names and choose **Connect account**.

Details: [Custom mail setup](custom-mail.md).

## 2. Gmail (about 15 minutes, once)

Google requires an app ID of your own. The app shows these four steps with the links when you choose **Google**:

1. Enable the Gmail, Calendar and People APIs in a new Google Cloud project.
2. Set up the Google Auth Platform: audience **External**, and add your own address under **Test users**.
3. Paste the permission list that Boltmail copies for you.
4. Create a **Desktop app** client, download its JSON file, and drop it on the Boltmail window.

Then sign in. Google warns that the app is not verified. That is expected for your own test app. While the project is in **Testing**, Google ends the sign-in after seven days, so you will need to sign in again each week. If your address is a Google Workspace address on your own domain, choose the **Internal** audience instead: no test users, no warning and no weekly sign-in.

Details: [Google setup](google-setup.md).

## 3. Outlook (about 10 minutes, once)

1. Open [Microsoft Entra](https://entra.microsoft.com/) → **App registrations → New registration**. Allow organizational directories and personal accounts.
2. Under **Authentication**, add **Mobile and desktop applications** with `http://localhost`.
3. Under **API permissions**, add the six Microsoft Graph permissions listed in [Microsoft setup](outlook.md).
4. Copy the **Application (client) ID**, choose **Microsoft** in Boltmail, paste it and sign in.

## 4. Checklist for each account

| Check | Gmail | Outlook | IMAP |
| --- | --- | --- | --- |
| Inbox shows the same mail and unread count as the website | | | |
| All folders and labels appear | | | |
| Open a newsletter, a long conversation and a message with attachments | | | |
| Send to yourself, then **Undo** one send | | | |
| Reply, reply all and forward. Check the conversation on the website | | | |
| Send and receive an attachment of about 20 MB | | | |
| Archive, star, mark unread and trash. Check each on the website | | | |
| Save a draft, quit, reopen, finish and send it | | | |
| Schedule a message for two minutes ahead | | | |
| Snooze a message until later today | | | |
| Insert a snippet with `;name` and **Tab** | | | |
| Set a 1-day reply reminder, then reply from another address. It should disappear | | | |
| Set a 1-day reply reminder with no reply. It should appear in **Review** the next day | | | |
| Create, move and delete a calendar event (skip for IMAP without CalDAV) | | | |
| Turn Wi-Fi off, read mail, queue a send, turn it back on | | | |
| Put the PC to sleep for an hour, wake it, check that new mail arrives | | | |
| Switch between all three accounts while one is sending | | | |
| Sign out, then sign in again | | | |

Use it for your normal mail for at least a week. Write down the time and account for anything wrong, and keep the website open to compare until then.

## What the automated tests do not prove

They use sample mail and simulated servers. They cannot show how a real provider limits requests, how a very large mailbox behaves, or whether sign-in lasts for weeks.
