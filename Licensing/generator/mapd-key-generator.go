package main

import (
	"bufio"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"io/ioutil"
	"log"
	"net/http"
	"os"
	"os/user"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	jwt "github.com/dgrijalva/jwt-go"
	"github.com/gorilla/handlers"
	"github.com/rs/cors"
	graceful "gopkg.in/tylerb/graceful.v1"
)

var (
	// Options
	flagAlg     = "RS256"
	flagKey     = flag.String("key", "", "path to key file or '-' to read from stdin")
	flagCompact = true
	port        = flag.Int("port", 8080, "port number")
	enableHTTPS = flag.Bool("enable-https", false, "enable https")
	flagServe   = flag.Bool("serve", false, "start web server")
	certFile    = flag.String("cert", "cert.pem", "certificate")
	keyFile     = flag.String("cert-key", "key.pem", "key")
	usersFile   = flag.String("users", "users.csv", "csv with user,pass")
	flagTrial   = flag.Bool("trial", true, "only generate trial keys")

	// Modes - exactly one of these is required
	flagSign = flag.String("sign", "", "path to claims object to sign, '-' to read from stdin, or '+' to use only -claim args")

	users map[string]string
)

type MapDClaims struct {
	Edition           string `json:"edition"`
	Issuer            string `json:"iss"`
	IsTrial           bool   `json:"is_trial"`
	NumSessions       int32  `json:"num_sessions"`
	NumGPUs           int32  `json:"num_gpus"`
	NumNodes          int32  `json:"num_nodes"`
	NotBefore         int64  `json:"nbf"`
	RemindStart       int64  `json:"remind_start"`
	SoftExpiration    int64  `json:"soft_exp"`
	ExpiresAt         int64  `json:"exp"`
	Email             string `json:"email"`
	Company           string `json:"company"`
	Name              string `json:"name"`
	AllowLDAP         bool   `json:"allow_ldap"`
	AllowDistributed  bool   `json:"allow_distributed"`
	AllowHA           bool   `json:"allow_ha"`
	AllowRendering    bool   `json:"allow_rendering"`
	AllowRfProp       bool   `json:"allow_rf_prop"`
	ImmerseEdition    string `json:"immerse_edition"`
	Nonce             string `json:"nonce"`
	UserID            string `json:"uid"`
	ValidationType    string `json:"validation_type"`
	HostID            string `json:"host_id"`
	MaxReleaseVersion string `json:"max_release_version"`
	jwt.StandardClaims
}

func getLogName(lvl string) string {
	n := filepath.Base(os.Args[0])
	h, _ := os.Hostname()
	us, _ := user.Current()
	u := us.Username
	t := time.Now().Format("20060102-150405")
	p := strconv.Itoa(os.Getpid())

	return n + "." + h + "." + u + ".log." + lvl + "." + t + "." + p
}

func signHandler(rw http.ResponseWriter, r *http.Request) {
	u, p, _ := r.BasicAuth()
	if pp, ok := users[u]; !ok || pp != p {
		http.Error(rw, "Unauthorized", http.StatusUnauthorized)
		return
	}

	var lic string
	var err error
	if len(r.FormValue("claims")) > 0 {
		tokIn := r.FormValue("claims")
		lic, err = signToken(tokIn)
	}
	if err != nil {
		log.Print(err)
		http.Error(rw, err.Error(), http.StatusBadRequest)
	}

	rw.Write([]byte(lic + "\n"))
}

func main() {

	// Usage message if you ask for -help or if you mess up inputs.
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, "Usage of %s:\n", os.Args[0])
		fmt.Fprintf(os.Stderr, "  One of the following flags is required: sign, verify\n")
		flag.PrintDefaults()
	}

	// Parse command line options
	flag.Parse()

	users = make(map[string]string)

	if *flagServe {
		j, err := os.Open(*usersFile)
		if err != nil {
			log.Fatalln("Users file inaccessible", *usersFile, err.Error())
		}
		scanner := bufio.NewScanner(j)
		for scanner.Scan() {
			ss := strings.SplitN(scanner.Text(), ",", 2)
			users[ss[0]] = ss[1]
		}
		if err := scanner.Err(); err != nil {
			fmt.Fprintln(os.Stderr, "Error parsing users file:", err)
		}
	}

	// Do the thing.  If something goes wrong, print error to stderr
	// and exit with a non-zero status code
	if *flagSign != "" {
		_, err := signToken("")
		if err != nil {
			log.Fatalln("Token signing failed", err.Error())
		}
		os.Exit(0)
	} else if !*flagServe {
		flag.Usage()
		os.Exit(1)
	}

	var alog io.Writer
	lf, err := os.OpenFile(getLogName("ALL"), os.O_WRONLY|os.O_CREATE, 0644)
	if err != nil {
		log.Fatal("Error opening log file: ", err)
	}
	defer lf.Close()
	log.SetOutput(lf)
	alog = lf
	mux := http.NewServeMux()
	mux.HandleFunc("/sign", signHandler)
	c := cors.New(cors.Options{
		AllowedHeaders: []string{"Accept", "Cache-Control", "Content-Type", "sessionid", "X-Requested-With"},
	})
	cmux := c.Handler(mux)
	cmux = handlers.LoggingHandler(alog, cmux)
	cmux = handlers.CompressHandler(cmux)

	srv := &graceful.Server{
		Timeout: 5 * time.Second,
		Server: &http.Server{
			Addr:    ":" + strconv.Itoa(*port),
			Handler: cmux,
		},
	}
	if *enableHTTPS {
		if _, err := os.Stat(*certFile); err != nil {
			log.Fatalln("Error opening certificate:", err)
		}
		if _, err := os.Stat(*keyFile); err != nil {
			log.Fatalln("Error opening keyfile:", err)
		}
		err = srv.ListenAndServeTLS(*certFile, *keyFile)
	} else {
		err = srv.ListenAndServe()
	}
}

// Helper func:  Read input from specified file or stdin
func loadData(p string) ([]byte, error) {
	if p == "" {
		return nil, fmt.Errorf("No path specified")
	}

	var rdr io.Reader
	if p == "-" {
		rdr = os.Stdin
	} else if p == "+" {
		return []byte("{}"), nil
	} else {
		if f, err := os.Open(p); err == nil {
			rdr = f
			defer f.Close()
		} else {
			return nil, err
		}
	}
	return ioutil.ReadAll(rdr)
}

// Create, sign, and output a token.  This is a great, simple example of
// how to use this library to create and sign a token.
func signToken(tokIn string) (string, error) {
	// get the token data from command line arguments
	var tokData []byte
	var err error
	if !*flagServe {
		tokData, err = loadData(*flagSign)
		if err != nil {
			return "", fmt.Errorf("Couldn't read token: %v", err)
		}
	} else {
		tokData = []byte(tokIn)
	}

	claims := MapDClaims{
		Edition:          "enterprise",
		Issuer:           "HEAVYAI",
		IsTrial:          true,
		NumGPUs:          -1,
		ImmerseEdition:   "advanced",
		NumNodes:         1,
		AllowLDAP:        false,
		AllowDistributed: false,
		AllowHA:          false,
		AllowRendering:   true,
		UserID:           "",
	}

	// parse the JSON of the claims
	if err := json.Unmarshal(tokData, &claims); err != nil {
		return "", fmt.Errorf("Couldn't parse claims JSON: %v", err)
	}

	// get the key
	var key interface{}
	key, err = loadData(*flagKey)
	if err != nil {
		return "", fmt.Errorf("Couldn't read key: %v", err)
	}

	// get the signing alg
	alg := jwt.GetSigningMethod(flagAlg)
	if alg == nil {
		return "", fmt.Errorf("Couldn't find signing method: %v", flagAlg)
	}

	if *flagTrial {
		nbf := time.Now().Unix()
		claims.NotBefore = nbf
		claims.ExpiresAt = nbf + 31*24*60*60 // valid for 31 days
		claims.IsTrial = true
		claims.AllowLDAP = false
		claims.AllowDistributed = false
		claims.AllowHA = false
		claims.NumNodes = 1
	}

	fmt.Fprintln(os.Stderr, "Edition: ", claims.Edition)
	fmt.Fprintln(os.Stderr, "Issuer: ", claims.Issuer)
	fmt.Fprintln(os.Stderr, "IsTrial: ", claims.IsTrial)
	fmt.Fprintln(os.Stderr, "NumSessions: ", claims.NumSessions)
	fmt.Fprintln(os.Stderr, "NumGPUs: ", claims.NumGPUs)
	fmt.Fprintln(os.Stderr, "NumNodes: ", claims.NumNodes)
	fmt.Fprintln(os.Stderr, "NotBefore: ", claims.NotBefore)
	fmt.Fprintln(os.Stderr, "RemindStart: ", claims.RemindStart)
	fmt.Fprintln(os.Stderr, "SoftExpiration: ", claims.SoftExpiration)
	fmt.Fprintln(os.Stderr, "ExpiresAt: ", claims.ExpiresAt)
	fmt.Fprintln(os.Stderr, "Email: ", claims.Email)
	fmt.Fprintln(os.Stderr, "Company: ", claims.Company)
	fmt.Fprintln(os.Stderr, "Name: ", claims.Name)
	fmt.Fprintln(os.Stderr, "AllowLDAP: ", claims.AllowLDAP)
	fmt.Fprintln(os.Stderr, "AllowDistributed: ", claims.AllowDistributed)
	fmt.Fprintln(os.Stderr, "AllowHA: ", claims.AllowHA)
	fmt.Fprintln(os.Stderr, "AllowRendering: ", claims.AllowRendering)
	fmt.Fprintln(os.Stderr, "AllowRfProp: ", claims.AllowRfProp)
	fmt.Fprintln(os.Stderr, "ImmerseEdition: ", claims.ImmerseEdition)
	fmt.Fprintln(os.Stderr, "Nonce: ", claims.Nonce)
	fmt.Fprintln(os.Stderr, "UserID: ", claims.UserID)
	fmt.Fprintln(os.Stderr, "ValidationType: ", claims.ValidationType)
	fmt.Fprintln(os.Stderr, "HostID: ", claims.HostID)
	fmt.Fprintln(os.Stderr, "MaxReleaseVersion: ", claims.MaxReleaseVersion)

	// create a new token
	token := jwt.NewWithClaims(alg, claims)

	if k, ok := key.([]byte); !ok {
		return "", fmt.Errorf("Couldn't convert key data to key")
	} else {
		key, err = jwt.ParseRSAPrivateKeyFromPEM(k)
		if err != nil {
			return "", err
		}
	}

	var lic string
	if out, err := token.SignedString(key); err == nil {
		lic = out
	} else {
		return "", fmt.Errorf("Error signing token: %v", err)
	}
	if !*flagServe {
		fmt.Println(lic)
	}

	return lic, nil
}
