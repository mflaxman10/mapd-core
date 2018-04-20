package main

import (
	"encoding/csv"
	"encoding/json"
	"errors"
	"flag"
	"log"
	"net/http"
	"os"
	"time"
)

var (
	authMap     map[string]string
	token       string
	enableHttps bool
	certFile    string
	keyFile     string
)

type AuthData struct {
	EmailAddress   string `json:"email_address"`
	Authenticated  bool   `json:"authenticated"`
	Type           string `json:"type"`
	Timestamp      int64  `json:"timestamp"`
	LastLogin      int64  `json:"last_login"`
	SessionExpires int64  `json:"session_expires"`
}
type AuthReturn struct {
	Data []AuthData `json:"data"`
}

func validateForm(r *http.Request) bool {
	for _, k := range []string{"email_address", "password", "token"} {
		if len(r.FormValue(k)) > 0 {
			return true
		}
	}
	return false
}

func authenticateHandler(rw http.ResponseWriter, r *http.Request) {
	var (
		status int
		err    error
	)

	defer func() {
		if err != nil {
			http.Error(rw, err.Error(), status)
		}
	}()

	if !validateForm(r) {
		status = http.StatusBadRequest
		err = errors.New("Missing required parameter")
		return
	}

	if r.FormValue("token") != token {
		status = http.StatusUnauthorized
		err = errors.New("Invalid token")
		return
	}

	p, ok := authMap[r.FormValue("email_address")]
	if !ok {
		status = http.StatusUnauthorized
		err = errors.New("Unknown email_address")
		return
	}
	if r.FormValue("password") != p {
		status = http.StatusUnauthorized
		err = errors.New("Invalid password")
		return
	}

	var ret AuthReturn
	var ad AuthData

	ad.Authenticated = true
	ad.Type = "sso"
	ad.EmailAddress = r.FormValue("email_address")
	ts := time.Now()
	ad.Timestamp = ts.Unix()
	ad.LastLogin = ts.Add(-1 * time.Hour).Unix()
	ad.SessionExpires = ts.Add(1 * time.Hour).Unix()

	ret.Data = append(ret.Data, ad)

	j, _ := json.Marshal(ret)
	rw.Write(j)
}

func init() {
	flag.StringVar(&token, "token", "1234567890", "shared auth token")
	var users string
	flag.StringVar(&users, "users", "users.csv", "csv of user,pass pairs")
	flag.StringVar(&certFile, "cert", "cert.pem", "cert file for HTTPS")
	flag.StringVar(&keyFile, "key", "key.pem", "key file for HTTPS")
	flag.BoolVar(&enableHttps, "enable-https", false, "enable HTTPS")
	flag.Parse()

	authMap = make(map[string]string)

	fin, _ := os.Open(users)
	defer fin.Close()
	r := csv.NewReader(fin)

	records, err := r.ReadAll()
	if err != nil {
		log.Fatal(err)
	}

	for _, rec := range records {
		log.Println(rec)
		authMap[rec[0]] = rec[1]
	}
}

func main() {
	http.HandleFunc("/authenticate", authenticateHandler)

	if enableHttps {
		if _, err := os.Stat(certFile); err != nil {
			log.Fatalln("Error opening certificate:", err)
		}
		if _, err := os.Stat(keyFile); err != nil {
			log.Fatalln("Error opening keyfile:", err)
		}
		log.Fatal(http.ListenAndServeTLS(":5000", certFile, keyFile, nil))
	} else {
		log.Fatal(http.ListenAndServe(":5000", nil))
	}

}
